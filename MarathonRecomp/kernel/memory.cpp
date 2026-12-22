#include <stdafx.h>
#include "memory.h"
#include "xdm.h"

#ifdef __SWITCH__
#include <os/logger.h>
#include <os/switch/libnx.h>
#include <os/switch/boot_screen_switch.h>

#include <cstdarg>

// The process heap (~3.2 GB in title override) is split in two: the newlib heap (host allocations, deko3d memory)
// and a pool whose 64 KB pages are mapped into the guest space on demand (as process code memory, see UpdateHostPages). svcMapPhysicalMemory isn't an
// option: it needs a system resource size in the NPDM, which the title-override host game doesn't have.
constexpr size_t SWITCH_HOST_HEAP_MAX = 0x80000000;
// shortcut: fixed pool (512 MB guest physical + image/function table + virtual commits); grow it if the guest runs out.
constexpr size_t SWITCH_GUEST_POOL_SIZE = 0x48000000;
// Left to the system (thread stacks, transfer memory for services).
constexpr size_t SWITCH_MEMORY_SLACK = 0x08000000;

// Only the first 512 MB of the 1.5 GB guest physical range is backed; o1heap is limited to it.
constexpr size_t SWITCH_PHYSICAL_MEMORY_SIZE = 0x20000000;
// Granularity of the guest backing (see UpdateHostPages).
constexpr size_t SWITCH_CHUNK_SIZE = 0x200000;

static uint64_t g_switchMemoryAvailable;
static uint64_t g_switchHeapSize;
static Result g_switchHeapResult;
static uint64_t g_switchHeapOverrideSize;
static uint64_t g_switchPoolBase;
static uint64_t g_switchPoolSize;

// Replaces libnx's heap setup, which would hand all memory to newlib. Runs before anything else, so it must not
// fail silently: the result is reported by userAppInit and the Memory constructor.
extern "C" void __libnx_initheap(void)
{
    extern char* fake_heap_start;
    extern char* fake_heap_end;

    uint64_t total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

    // hbloader already gave the process heap all free memory (heap override); it counts as used, but we
    // can shrink it, so it's available too.
    void* overrideAddr = envHasHeapOverride() ? envGetHeapOverrideAddr() : nullptr;
    uint64_t overrideSize = envHasHeapOverride() ? envGetHeapOverrideSize() : 0;
    uint64_t usedWithoutHeap = used > overrideSize ? used - overrideSize : 0;
    g_switchHeapOverrideSize = overrideSize;
    g_switchMemoryAvailable = total > usedWithoutHeap ? total - usedWithoutHeap : 0;

    // With too little memory (applet mode) give everything to newlib so the error screen can come up.
    uint64_t pool = SWITCH_GUEST_POOL_SIZE;
    uint64_t size = 0;
    if (g_switchMemoryAvailable > pool + SWITCH_MEMORY_SLACK + 0x10000000)
    {
        size = std::min<uint64_t>(SWITCH_HOST_HEAP_MAX, g_switchMemoryAvailable - pool - SWITCH_MEMORY_SLACK);
    }
    else
    {
        size = g_switchMemoryAvailable / 2;
        pool = 0;
    }
    size &= ~uint64_t(0x1FFFFF); // svcSetHeapSize wants 2 MB granularity

    void* addr = nullptr;
    if (overrideAddr != nullptr)
    {
        // hbloader keeps the NRO it loaded (now mapped as our code) at the start of the heap and hands out only
        // the part after it. Resize from the top so the heap ends `size + pool` past the override start; the heap
        // base svcSetHeapSize returns points at that NRO and must not be used.
        uint64_t heapBase = 0;
        svcGetInfo(&heapBase, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
        uint64_t prefix = uint64_t(overrideAddr) - heapBase;
        uint64_t total = (prefix + size + pool + 0x1FFFFF) & ~uint64_t(0x1FFFFF);

        void* base = nullptr;
        g_switchHeapResult = svcSetHeapSize(&base, total);
        addr = overrideAddr;
        if (R_SUCCEEDED(g_switchHeapResult) && base != nullptr)
        {
            // 2 MB-aligned like the guest chunks, so the kernel can back them with 2 MB pages (fewer TLB misses);
            // the round-up of `total` above pays for the gap.
            g_switchPoolBase = (uint64_t(overrideAddr) + size + 0x1FFFFF) & ~uint64_t(0x1FFFFF);
            g_switchPoolSize = uint64_t(base) + total - g_switchPoolBase;
        }
        else
        {
            size = overrideSize;
        }
    }
    else
    {
        g_switchHeapResult = svcSetHeapSize(&addr, size + pool);
        if (R_SUCCEEDED(g_switchHeapResult))
        {
            g_switchPoolBase = uint64_t(addr) + size;
            g_switchPoolSize = pool;
        }
        else
        {
            addr = nullptr;
            size = 0;
        }
    }

    g_switchHeapSize = size;
    fake_heap_start = (char*)addr;
    fake_heap_end = (char*)addr + size;
}

// The boot screen (boot_screen_switch.cpp) animates until the swap chain takes the screen; the text console is only
// brought up for fatal errors (SwitchFatal), and then shows the boot steps and game log too.
static bool g_switchBootConsole;
// Guest threads log from anywhere: drawing the console unlocked, or while the swap chain tears it down, crashed or hung the game.
static std::mutex g_switchBootConsoleMutex;

extern "C" void SwitchBootConsoleExit()
{
    // Called right before the swap chain binds the window.
    SwitchBootScreenStop();

    std::lock_guard lock(g_switchBootConsoleMutex);
    if (!g_switchBootConsole)
        return;

    g_switchBootConsole = false;
    consoleExit(nullptr);
    // stdout would otherwise still point at the closed console.
    freopen("sdmc:/switch/MarathonRecomp/stdout.txt", "w", stdout);
}

// Shows a game log line on the console while it is up (called by the logger).
extern "C" void SwitchBootConsolePrint(const char* line)
{
    std::lock_guard lock(g_switchBootConsoleMutex);
    if (g_switchBootConsole)
    {
        puts(line);
        fflush(stdout);
        consoleUpdate(nullptr);
    }
}

// Startup breadcrumbs, appended and closed per line so they survive a crash before the logger exists.
static void SwitchBootLog(const char* format, ...)
{
    va_list args;
    va_start(args, format);

    std::unique_lock lock(g_switchBootConsoleMutex);
    if (g_switchBootConsole)
    {
        va_list copy;
        va_copy(copy, args);
        vprintf(format, copy);
        va_end(copy);
        putchar('\n');
        fflush(stdout);
        consoleUpdate(nullptr);
    }

    FILE* file = fopen("sdmc:/switch/MarathonRecomp/boot.txt", "a");
    if (file != nullptr)
    {
        vfprintf(file, format, args);
        fputc('\n', file);
        fclose(file);
    }

    va_end(args);
}

// libnx calls this right after __appInit mounts the SD card: the earliest point a file can be written.
extern "C" void userAppInit(void)
{
    // The forwarder's own title settings block the screenshot button.
    appletSetScreenShotPermission(AppletScreenShotPermission_Enable);
    remove("sdmc:/switch/MarathonRecomp/boot.txt");
    // stdout has no console now; keep it in a file (SwitchBootConsoleExit did this after closing the console).
    freopen("sdmc:/switch/MarathonRecomp/stdout.txt", "w", stdout);
    SwitchBootScreenStart();
    SwitchBootLog("Marathon Recompiled is starting...\n");
    SwitchBootLog("appinit: available 0x%llX, heap 0x%llX (rc 0x%X), guest pool 0x%llX, hbloader heap override 0x%llX",
        (unsigned long long)g_switchMemoryAvailable, (unsigned long long)g_switchHeapSize, g_switchHeapResult,
        (unsigned long long)g_switchPoolSize, (unsigned long long)g_switchHeapOverrideSize);
}

// A text screen instead of a silent exit when the process can't run (e.g. launched from the album).
[[noreturn]] static void SwitchFatal(const char* format, ...)
{
    char message[512];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    SwitchBootLog("FATAL: %s", message);

    if (!g_switchBootConsole)
    {
        SwitchBootScreenStop(); // release the window before the console takes it
        consoleInit(nullptr);
    }
    consoleClear();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    printf("Sonic 2006 Switch Edition cannot start:\n\n%s\n\n"
           "Launch it by holding R while starting a game (title override), not from the album.\n\n"
           "Press + to exit.\n", message);

    while (appletMainLoop())
    {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;

        consoleUpdate(nullptr);
    }

    consoleExit(nullptr);
    exit(1);
}

// For main.cpp: the PC installer wizard can't run on the Switch, the game files are copied to the SD card instead.
[[noreturn]] void SwitchFatalMissingGame(const char* path)
{
    SwitchFatal("Game files not found: %s is missing.\n\nCopy the files of your copy of the game (Xbox 360 disc contents) to\nsdmc:/switch/MarathonRecomp/game/", path);
}
#else
constexpr size_t DEFAULT_HOST_MEMORY_BEGIN = 0x100000000;
#endif
#ifdef __SWITCH__
// The kernel keeps one memory block per code-memory mapping (adjacent ones aren't merged) and a process gets ~20000,
// so the guest space is backed in 2 MB chunks and runs of chunks are mapped with one call. Chunks come from the pool
// in order and are never returned: as on PC, where all 4 GB stay committed, decommitted memory stays backed.
// shortcut: no reuse of pool memory, add a free list if the guest runs the pool dry.
static uint64_t g_poolNextChunk;
// Own process handle (passed by hbloader): code-memory mapping takes it explicitly.
static Handle g_switchProcess = INVALID_HANDLE;
static uint32_t g_switchLazyFaults;
// Start of our module, so fault addresses in boot.txt can be fed to addr2line.
static uint64_t g_switchModuleBase;
extern "C" char _start[];

static void SwitchLogMappingState(const char* what, uint64_t address, Result rc)
{
    uint32_t blocks = 0, guestBlocks = 0;
    uint64_t guestBegin = uint64_t(g_memory.base), guestEnd = guestBegin + PPC_MEMORY_SIZE;
    for (uint64_t addr = 0; blocks < 1000000;)
    {
        MemoryInfo info{};
        u32 pageInfo = 0;
        if (R_FAILED(svcQueryMemory(&info, &pageInfo, addr)) || info.size == 0)
            break;
        blocks++;
        if (info.addr < guestEnd && info.addr + info.size > guestBegin)
            guestBlocks++;
        uint64_t next = info.addr + info.size;
        if (next <= addr)
            break;
        addr = next;
    }

    SwitchBootLog("%s failed at 0x%llX: 0x%X; %llu of %llu pool chunks used, %u lazy faults, %u memory blocks (%u in guest space)", what,
        (unsigned long long)address, rc, (unsigned long long)g_poolNextChunk, (unsigned long long)(g_switchPoolSize / SWITCH_CHUNK_SIZE),
        g_switchLazyFaults, blocks, guestBlocks);
}

template <bool Map>
bool Memory::UpdateHostPages(uint64_t begin, uint64_t end)
{
    if constexpr (!Map)
        return true;

    uint64_t poolChunks = g_switchPoolSize / SWITCH_CHUNK_SIZE;
    uint64_t chunk = begin / SWITCH_CHUNK_SIZE;
    uint64_t endChunk = (end + SWITCH_CHUNK_SIZE - 1) / SWITCH_CHUNK_SIZE;

    while (chunk < endChunk)
    {
        if (hostMapped[chunk])
        {
            chunk++;
            continue;
        }

        uint64_t runEnd = chunk;
        while (runEnd < endChunk && !hostMapped[runEnd])
            runEnd++;

        uint64_t count = runEnd - chunk;
        if (g_poolNextChunk + count > poolChunks)
        {
            SwitchLogMappingState("pool exhausted", chunk * SWITCH_CHUNK_SIZE, 0);
            return false;
        }

        uint64_t target = uint64_t(base) + chunk * SWITCH_CHUNK_SIZE;
        uint64_t source = g_switchPoolBase + g_poolNextChunk * SWITCH_CHUNK_SIZE;
        uint64_t size = count * SWITCH_CHUNK_SIZE;
        // Code memory maps anywhere in the ASLR region on 36- and 39-bit address spaces alike (svcMapMemory is
        // limited to the 2 GB stack region on 39-bit); the permission change makes it plain RW data.
        Result rc = svcMapProcessCodeMemory(g_switchProcess, target, source, size);
        const char* failed = "svcMapProcessCodeMemory";
        if (R_SUCCEEDED(rc))
        {
            rc = svcSetProcessMemoryPermission(g_switchProcess, target, size, Perm_Rw);
            failed = "svcSetProcessMemoryPermission";
            if (R_FAILED(rc))
                svcUnmapProcessCodeMemory(g_switchProcess, target, source, size);
        }

        if (R_FAILED(rc))
        {
            SwitchLogMappingState(failed, chunk * SWITCH_CHUNK_SIZE, rc);
            LOGF_ERROR("Mapping guest memory failed at 0x{:X}: 0x{:X}", chunk * SWITCH_CHUNK_SIZE, rc);
            return false;
        }

        // Pool memory keeps old heap contents; the guest expects fresh memory to read as zero.
        memset((void*)target, 0, size);
        g_poolNextChunk += count;
        for (; chunk < runEnd; chunk++)
            hostMapped[chunk] = true;
    }

    return true;
}
bool Memory::HandleHostFault(uint64_t hostAddress)
{
    uint64_t offset = hostAddress - uint64_t(base);
    if (base == nullptr || offset >= PPC_MEMORY_SIZE)
        return false;

    {
        std::lock_guard lock(pageMutex);
        UpdateHostPages<true>(offset, offset + 1);
    }

    // Also true when another thread mapped the page first; false for a real permission fault.
    MemoryInfo info{};
    u32 pageInfo = 0;
    return R_SUCCEEDED(svcQueryMemory(&info, &pageInfo, hostAddress)) && (info.perm & Perm_Rw) == Perm_Rw;
}

// Guest code touches addresses nobody allocated and expects zeros (on PC all 4 GB are committed), so guest pages are
// also mapped on first access. hbloader forwards user exceptions to the .nro's crt0, which jumps here while the
// thread is still in the kernel's exception state. libnx's own entry leaves that state before calling its handler,
// so it can't resume the thread; this one handles the fault in place and resumes with a single svcReturnFromException.

// Process-local exception info the kernel resumes from (x0-x8, lr, sp, pc) or reports in the crash log.
struct SwitchExceptionInfo
{
    u64 x[9];
    u64 lr;
    u64 sp;
    u64 pc;
    u32 pstate;
    u32 afsr0;
    u32 afsr1;
    u32 esr;
    u64 far;
};
static_assert(offsetof(SwitchExceptionInfo, far) == 0x70);

// Referenced only from the asm below.
extern "C" { alignas(16) u8 g_switchExceptionStack[0x10000]; }

// 0 resumes the faulting instruction; anything else hands the exception to the kernel (crash report) as before.
extern "C" Result SwitchHandleException(u32 type, const SwitchExceptionInfo* info)
{
    uint32_t exceptionClass = info->esr >> 26;
    bool dataAbort = exceptionClass == 0x24 || exceptionClass == 0x25;
    uint64_t guestOffset = info->far - uint64_t(g_memory.base);
    // Counted, not logged: writing a line to the SD card stalled the game for tens of milliseconds.
    if (dataAbort && guestOffset < PPC_MEMORY_SIZE)
        g_switchLazyFaults++;

    if (dataAbort && g_memory.HandleHostFault(info->far))
        return 0;

    SwitchBootLog("EXCEPTION: type 0x%X esr 0x%X far 0x%llX pc 0x%llX lr 0x%llX sp 0x%llX (guest base %p)", type, info->esr,
        (unsigned long long)info->far, (unsigned long long)info->pc, (unsigned long long)info->lr, (unsigned long long)info->sp, (void*)g_memory.base);
    return 0xF801;
}

// x0 = exception type, x1 = info. The kernel restores x0-x8, lr, sp and pc from the info, so only x9-x18, q0-q31,
// fpcr and fpsr (what a C call may clobber) are saved, on a private stack.
asm(R"(
    .section .text.__libnx_exception_entry, "ax", %progbits
    .global __libnx_exception_entry
    .type __libnx_exception_entry, %function
    .balign 4
__libnx_exception_entry:
    adrp x2, g_switchExceptionStack
    add x2, x2, :lo12:g_switchExceptionStack
    add x2, x2, #0x10, lsl #12
    mov sp, x2
    sub sp, sp, #608
    stp x9, x10, [sp, #0]
    stp x11, x12, [sp, #16]
    stp x13, x14, [sp, #32]
    stp x15, x16, [sp, #48]
    stp x17, x18, [sp, #64]
    stp q0, q1, [sp, #96]
    stp q2, q3, [sp, #128]
    stp q4, q5, [sp, #160]
    stp q6, q7, [sp, #192]
    stp q8, q9, [sp, #224]
    stp q10, q11, [sp, #256]
    stp q12, q13, [sp, #288]
    stp q14, q15, [sp, #320]
    stp q16, q17, [sp, #352]
    stp q18, q19, [sp, #384]
    stp q20, q21, [sp, #416]
    stp q22, q23, [sp, #448]
    stp q24, q25, [sp, #480]
    stp q26, q27, [sp, #512]
    stp q28, q29, [sp, #544]
    stp q30, q31, [sp, #576]
    mrs x2, fpcr
    mrs x3, fpsr
    stp x2, x3, [sp, #80]
    bl SwitchHandleException
    mov w8, w0
    ldp x2, x3, [sp, #80]
    msr fpcr, x2
    msr fpsr, x3
    ldp q0, q1, [sp, #96]
    ldp q2, q3, [sp, #128]
    ldp q4, q5, [sp, #160]
    ldp q6, q7, [sp, #192]
    ldp q8, q9, [sp, #224]
    ldp q10, q11, [sp, #256]
    ldp q12, q13, [sp, #288]
    ldp q14, q15, [sp, #320]
    ldp q16, q17, [sp, #352]
    ldp q18, q19, [sp, #384]
    ldp q20, q21, [sp, #416]
    ldp q22, q23, [sp, #448]
    ldp q24, q25, [sp, #480]
    ldp q26, q27, [sp, #512]
    ldp q28, q29, [sp, #544]
    ldp q30, q31, [sp, #576]
    ldp x9, x10, [sp, #0]
    ldp x11, x12, [sp, #16]
    ldp x13, x14, [sp, #32]
    ldp x15, x16, [sp, #48]
    ldp x17, x18, [sp, #64]
    mov w0, w8
    svc 0x28
    brk #0
    .size __libnx_exception_entry, . - __libnx_exception_entry
    .text
)");
#endif

#if defined(__SWITCH__)
// See PPC_CALL_INDIRECT_FUNC in ppc_context.h: a call through a corrupt pointer is skipped and returns 0.
void SwitchLogGuestMemory(uint8_t* base, const char* label, uint32_t place); // os/switch/heap_guard_switch.cpp
void SwitchHostStack(uint32_t* frames, uint32_t count);

extern "C" void PPCBadIndirectCall(PPCContext& ctx, uint32_t target)
{
    static std::atomic<uint32_t> s_count;
    if (s_count++ < 16)
    {
        uint32_t frames[12];
        SwitchHostStack(frames, 12);
        fprintf(stderr, "bad indirect call to 0x%08X skipped: r3 0x%08X r4 0x%08X r31 0x%08X, frames:", target, ctx.r3.u32, ctx.r4.u32, ctx.r31.u32);
        for (const uint32_t frame : frames)
            fprintf(stderr, " +0x%x", frame);
        fputc('\n', stderr);
        SwitchLogGuestMemory(g_memory.base, "bad object", ctx.r3.u32);
    }
    ctx.r3.u64 = 0;
}
#endif

Memory::Memory()
{
#if defined(__SWITCH__)
    u64 aliasBase = 0;
    u64 aliasSize = 0;

    svcGetInfo(&aliasBase, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&aliasSize, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);

    SwitchBootLog("boot: applet type %d, memory available 0x%llX, heap 0x%llX (rc 0x%X), alias 0x%llX+0x%llX",
        int(appletGetAppletType()), (unsigned long long)g_switchMemoryAvailable, (unsigned long long)g_switchHeapSize,
        g_switchHeapResult, (unsigned long long)aliasBase, (unsigned long long)aliasSize);

    u64 coreMask = 0, priorityMask = 0;
    svcGetInfo(&coreMask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&priorityMask, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    SwitchBootLog("boot: core mask 0x%llX, priority mask 0x%llX", (unsigned long long)coreMask, (unsigned long long)priorityMask);

    if (appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication)
        SwitchFatal("Not running as an application (applet mode has ~400 MB of memory).");

    if (g_switchHeapSize == 0)
        SwitchFatal("Heap allocation failed (0x%X), %llu MB available.", g_switchHeapResult, (unsigned long long)(g_switchMemoryAvailable >> 20));

    // The image and the function lookup table that follows it, plus the backed part of the physical range.
    static_assert(PPC_IMAGE_BASE + PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2 + PPC_SMALL_PAGE_SIZE < PPC_PHYSICAL_MEMORY_BEGIN);
    uint64_t imageEnd = (PPC_IMAGE_BASE + PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2 + PPC_SMALL_PAGE_SIZE + SWITCH_CHUNK_SIZE - 1) & ~uint64_t(SWITCH_CHUNK_SIZE - 1);
    uint64_t guestNeeded = (imageEnd - PPC_IMAGE_BASE) + SWITCH_PHYSICAL_MEMORY_SIZE;

    if (g_switchPoolSize < guestNeeded)
        SwitchFatal("Not enough memory for the guest: pool %llu MB, %llu MB needed (%llu MB available).", (unsigned long long)(g_switchPoolSize >> 20),
            (unsigned long long)(guestNeeded >> 20), (unsigned long long)(g_switchMemoryAvailable >> 20));

    g_switchModuleBase = uint64_t(_start);
    g_switchProcess = envGetOwnProcessHandle();
    if (g_switchProcess == INVALID_HANDLE)
        SwitchFatal("No own process handle (needs hbloader in title override).");

    // 4 GB of free ASLR address space for the guest, reserved so libnx (thread stacks, deko3d) stays out of it.
    virtmemLock();
    void* guestSpace = virtmemFindCodeMemory(PPC_MEMORY_SIZE, PPC_SMALL_PAGE_SIZE);
    if (guestSpace != nullptr)
        virtmemAddReservation(guestSpace, PPC_MEMORY_SIZE);
    virtmemUnlock();

    if (guestSpace == nullptr)
        SwitchFatal("No 4 GB of free address space for the guest.");

    base = (uint8_t*)guestSpace;

    if (!UpdateHostPages<true>(PPC_IMAGE_BASE, imageEnd) ||
        !UpdateHostPages<true>(PPC_PHYSICAL_MEMORY_BEGIN, PPC_PHYSICAL_MEMORY_BEGIN + SWITCH_PHYSICAL_MEMORY_SIZE))
    {
        SwitchFatal("Mapping guest memory failed (see boot.txt / log.txt).");
    }

    SwitchBootLog("boot: guest memory mapped at %p, %llu of %llu pool chunks used", (void*)base, (unsigned long long)g_poolNextChunk,
        (unsigned long long)(g_switchPoolSize / SWITCH_CHUNK_SIZE));
    // The virtual range (0x20000..0x70000000) is mapped on demand in UpdatePages.
#elif defined(_WIN32)
    base = (uint8_t*)VirtualAlloc((void*)DEFAULT_HOST_MEMORY_BEGIN, PPC_MEMORY_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (base == nullptr)
        base = (uint8_t*)VirtualAlloc(nullptr, PPC_MEMORY_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (base == nullptr)
        return;

    DWORD oldProtect;
    VirtualProtect(base, PPC_VIRTUAL_MEMORY_BEGIN, PAGE_NOACCESS, &oldProtect);
#else
    base = (uint8_t*)mmap((void*)DEFAULT_HOST_MEMORY_BEGIN, PPC_MEMORY_SIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

    if (base == (uint8_t*)MAP_FAILED)
        base = (uint8_t*)mmap(nullptr, PPC_MEMORY_SIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

    if (base == nullptr)
        return;

    mprotect(base, PPC_VIRTUAL_MEMORY_BEGIN, PROT_NONE);
#endif

    for (size_t i = 0; PPCFuncMappings[i].guest != 0; i++)
    {
        if (PPCFuncMappings[i].host != nullptr)
            InsertFunction(PPCFuncMappings[i].guest, PPCFuncMappings[i].host);
    }

#ifdef __SWITCH__
    physicalHeap = o1heapInit(Translate(PPC_PHYSICAL_MEMORY_BEGIN), SWITCH_PHYSICAL_MEMORY_SIZE);
#else
    physicalHeap = o1heapInit(Translate(PPC_PHYSICAL_MEMORY_BEGIN), PPC_PHYSICAL_MEMORY_END - PPC_PHYSICAL_MEMORY_BEGIN);
#endif
}

uint32_t Memory::GetVirtualUsage()
{
    std::lock_guard lock(pageMutex);
    return committedPageCount * PPC_SMALL_PAGE_SIZE;
}

bool Memory::IsVirtualCommitted(uint32_t address)
{
    std::lock_guard lock(pageMutex);
    return committedPages[(address - PPC_VIRTUAL_MEMORY_BEGIN) / PPC_SMALL_PAGE_SIZE];
}

uint32_t Memory::GetPhysicalUsage()
{
    std::lock_guard physicalHeapLock(physicalMutex);
    return o1heapGetDiagnostics(physicalHeap).allocated;
}

void* Memory::AllocPhysical(size_t size, size_t alignment)
{
    size = std::max<size_t>(1, size);
    alignment = alignment == 0 ? 0x1000 : std::max<size_t>(16, alignment);

    std::lock_guard lock(physicalMutex);

    void* ptr = o1heapAllocate(physicalHeap, size + alignment);
    size_t aligned = ((size_t)ptr + alignment) & ~(alignment - 1);

    *((void**)aligned - 1) = ptr;
    *((size_t*)aligned - 2) = size + O1HEAP_ALIGNMENT;

    return (void*)aligned;
}

void Memory::FreePhysical(void* ptr)
{
    std::lock_guard lock(physicalMutex);
    o1heapFree(physicalHeap, *((void**)ptr - 1));
}

uint32_t Memory::AllocateVirtual(uint32_t& address, uint32_t& size, uint32_t type)
{
    // Page size is a property of the region, as on hardware
    bool large = address != 0 ? address >= PPC_LARGE_PAGE_MEMORY_BEGIN : (type & X_MEM_LARGE_PAGES) != 0;
    uint32_t pageSize = large ? PPC_LARGE_PAGE_SIZE : PPC_SMALL_PAGE_SIZE;

    uint64_t end = (uint64_t(address) + size + pageSize - 1) & ~uint64_t(pageSize - 1);
    uint32_t begin = address & ~(pageSize - 1);
    uint32_t regionSize = uint32_t(end - begin);

    if (regionSize == 0)
        return STATUS_INVALID_PARAMETER;

    std::lock_guard lock(virtualMutex);

    if (begin == 0)
    {
        uint32_t rangeBegin = large ? PPC_LARGE_PAGE_MEMORY_BEGIN : PPC_VIRTUAL_MEMORY_BEGIN;
        uint32_t rangeEnd = large ? PPC_VIRTUAL_MEMORY_END : PPC_LARGE_PAGE_MEMORY_BEGIN;

        // First fit, bottom up
        begin = rangeBegin;

        for (auto it = reservations.lower_bound(rangeBegin); it != reservations.end() && it->first < rangeEnd; ++it)
        {
            if (it->first - begin >= regionSize)
                break;

            begin = it->first + it->second;
        }

        if (rangeEnd - begin < regionSize)
            return STATUS_NO_MEMORY;

        end = begin + regionSize;
        reservations.emplace(begin, regionSize);
    }
    else
    {
        // Reserving at a fixed address isn't supported
        assert((type & X_MEM_RESERVE) == 0);

        auto reservation = reservations.upper_bound(begin);
        if (reservation == reservations.begin() || end > std::prev(reservation)->first + std::prev(reservation)->second)
            return STATUS_CONFLICTING_ADDRESSES;
    }

    if ((type & X_MEM_COMMIT) != 0)
        UpdatePages<true>(begin, uint32_t(end), (type & X_MEM_NOZERO) == 0);

    address = begin;
    size = regionSize;

    return STATUS_SUCCESS;
}

uint32_t Memory::FreeVirtual(uint32_t& address, uint32_t& size, uint32_t type)
{
    std::lock_guard lock(virtualMutex);

    auto reservation = reservations.upper_bound(address);
    if (reservation == reservations.begin())
        return STATUS_MEMORY_NOT_ALLOCATED;

    --reservation;

    uint32_t begin = reservation->first;
    uint32_t end = reservation->first + reservation->second;

    if (address >= end)
        return STATUS_MEMORY_NOT_ALLOCATED;

    if ((type & X_MEM_RELEASE) != 0)
    {
        if (address != begin)
            return STATUS_FREE_VM_NOT_AT_BASE;

        reservations.erase(reservation);
    }
    else
    {
        uint32_t pageSize = begin >= PPC_LARGE_PAGE_MEMORY_BEGIN ? PPC_LARGE_PAGE_SIZE : PPC_SMALL_PAGE_SIZE;
        begin = address & ~(pageSize - 1);

        // A size of zero decommits to the end of the reservation
        if (size != 0)
            end = uint32_t(std::min<uint64_t>((uint64_t(address) + size + pageSize - 1) & ~uint64_t(pageSize - 1), end));
    }

    UpdatePages<false>(begin, end);

    address = begin;
    size = end - begin;

    return STATUS_SUCCESS;
}

template <bool Commit>
void Memory::UpdatePages(uint32_t begin, uint32_t end, bool zero)
{
    std::lock_guard lock(pageMutex);

#ifdef __SWITCH__
    // shortcut: a failed map is only logged, the guest then faults on first access; return a status when this matters.
    // Pages may already be backed (mapped on fault), so newly committed ones are still zeroed below.
    UpdateHostPages<Commit>(begin, end);
#endif

    // Only pages that weren't already committed are zeroed, as on hardware
    for (uint32_t page = (begin - PPC_VIRTUAL_MEMORY_BEGIN) / PPC_SMALL_PAGE_SIZE; page < (end - PPC_VIRTUAL_MEMORY_BEGIN) / PPC_SMALL_PAGE_SIZE; page++)
    {
        if (committedPages[page] == Commit)
            continue;

        committedPages[page] = Commit;
        committedPageCount += Commit ? 1 : -1;

        if (Commit && zero)
            memset(Translate(PPC_VIRTUAL_MEMORY_BEGIN + page * PPC_SMALL_PAGE_SIZE), 0, PPC_SMALL_PAGE_SIZE);
    }
}

void* MmGetHostAddress(uint32_t ptr)
{
    // Not Translate: xpointer(T*) subtracts MmGetHostAddress(0) as the guest base, which must not be null (it only
    // worked on PC because the base there is 0x100000000, so truncating a host pointer gave the guest address).
    return g_memory.base + ptr;
}
