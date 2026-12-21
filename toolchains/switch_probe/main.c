// Minimal Switch probe: same heap setup as MarathonRecomp (kernel/memory.cpp), prints the memory numbers and
// tries svcMapPhysicalMemory in the alias region. Isolates "can't even start" problems from the big NRO.
#include <switch.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <malloc.h>

static u64 g_total, g_used, g_override, g_heap;
static Result g_heapRc;

void __libnx_initheap(void)
{
    extern char* fake_heap_start;
    extern char* fake_heap_end;

    svcGetInfo(&g_total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    void* overrideAddr = envHasHeapOverride() ? envGetHeapOverrideAddr() : NULL;
    g_override = envHasHeapOverride() ? envGetHeapOverrideSize() : 0;

    u64 size = 0x10000000; // 256 MB is plenty for the probe
    void* addr = NULL;
    if (overrideAddr)
    {
        // Same as the game: shrink from the top, keep using hbloader's region (the heap base holds the NRO).
        u64 heapBase = 0;
        svcGetInfo(&heapBase, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
        u64 prefix = (u64)overrideAddr - heapBase;
        u64 want = size < g_override ? size : g_override;
        u64 total = (prefix + want + 0x1FFFFF) & ~(u64)0x1FFFFF;
        void* base = NULL;
        g_heapRc = total <= prefix + g_override ? svcSetHeapSize(&base, total) : 0;
        addr = overrideAddr;
        size = (R_SUCCEEDED(g_heapRc) && base) ? (u64)base + total - (u64)overrideAddr : g_override;
    }
    else
    {
        g_heapRc = svcSetHeapSize(&addr, size);
        if (R_FAILED(g_heapRc)) { addr = NULL; size = 0; }
    }

    g_heap = size;
    fake_heap_start = (char*)addr;
    fake_heap_end = (char*)addr + size;
}

static FILE* g_file;

static void Out(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);

    if (g_file)
    {
        va_start(args, format);
        vfprintf(g_file, format, args);
        va_end(args);
        fflush(g_file);
    }
}

int main(int argc, char* argv[])
{
    consoleInit(NULL);
    g_file = fopen("sdmc:/switch/MarathonRecomp/probe.txt", "w");

    Out("MarathonRecomp probe\n\n");
    Out("applet type: %d (0 = application)\n", (int)appletGetAppletType());
    Out("total 0x%lX used 0x%lX heap override 0x%lX\n", g_total, g_used, g_override);
    Out("heap 0x%lX (svcSetHeapSize rc 0x%X)\n", g_heap, g_heapRc);

    u64 aliasBase = 0, aliasSize = 0, usedNow = 0;
    svcGetInfo(&aliasBase, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&aliasSize, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&usedNow, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    Out("alias 0x%lX + 0x%lX, used now 0x%lX\n", aliasBase, aliasSize, usedNow);

    // Same calls the game makes: 512 MB of guest physical memory in the alias region.
    Result rc = svcMapPhysicalMemory((void*)(aliasBase + 0xA0000000), 0x20000000);
    Out("svcMapPhysicalMemory 512 MB: rc 0x%X\n", rc);
    if (R_SUCCEEDED(rc))
        Out("unmap: rc 0x%X\n", svcUnmapPhysicalMemory((void*)(aliasBase + 0xA0000000), 0x20000000));

    // What the game uses now: heap pages mapped as process code memory, then made RW.
    Handle proc = envGetOwnProcessHandle();
    void* src = memalign(0x10000, 0x10000);
    virtmemLock();
    void* dst = virtmemFindCodeMemory(0x10000, 0x10000);
    virtmemUnlock();
    Out("own process handle 0x%X, code space %p\n", proc, dst);
    rc = (src && dst) ? svcMapProcessCodeMemory(proc, (u64)dst, (u64)src, 0x10000) : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    Out("svcMapProcessCodeMemory 64 KB: rc 0x%X\n", rc);
    if (R_SUCCEEDED(rc))
    {
        Result prc = svcSetProcessMemoryPermission(proc, (u64)dst, 0x10000, Perm_Rw);
        Out("svcSetProcessMemoryPermission RW: rc 0x%X\n", prc);
        if (R_SUCCEEDED(prc))
        {
            volatile u32* p = (volatile u32*)dst;
            p[0] = 0x12345678;
            Out("write/read through mapping: %s\n", p[0] == 0x12345678 ? "ok" : "MISMATCH");
        }
        Out("unmap: rc 0x%X\n", svcUnmapProcessCodeMemory(proc, (u64)dst, (u64)src, 0x10000));
    }
    free(src);

    Out("\nfile write: %s\nPress + to exit.\n", g_file ? "ok" : "FAILED");
    if (g_file)
        fclose(g_file);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    while (appletMainLoop())
    {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(NULL);
    }

    consoleExit(NULL);
    return 0;
}
