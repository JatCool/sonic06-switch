// plume backend for deko3d (Nintendo Switch). Modelled on plume's Vulkan/Metal backends.
//
// shortcut: every buffer/texture owns its own DkMemBlock (page granularity, no suballocation); fine while
// bringing the backend up, switch to a pooled allocator if memblock count or waste becomes a problem.
// shortcut: barriers are full GPU barriers; plume's fine-grained barrier info is ignored.
// Resource binding follows plume_deko3d_shader.h; draws are skipped while a pipeline has no DKSH shaders.

#include "plume_deko3d.h"
#include "plume_deko3d_convert.h"
#include "plume_deko3d_shader.h"

#include <sys/stat.h>
#include <os/switch/libnx.h>
extern "C" {
#include <switch/nvidia/map.h>
#include <switch/nvidia/address_space.h>
}
#include <deko3d.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <atomic>
#include <mutex>
#include <vector>
#include <user/config.h>
#include <utils/atomic_wait.h>

// kernel/memory.cpp: closes the boot text console that owns the window until the swap chain exists.
extern "C" void SwitchBootConsoleExit();
// Start of the module (libnx crt0), for module-relative addresses in the watchdog log.
extern "C" char _start[];

// Linked with --wrap: deko3d's swap chain acquire ends in this. It aborts on failure without saying why, so the
// result goes to stderr.txt, and a failure is retried for a while in case it is transient.
extern "C" Result __real_nwindowDequeueBuffer(NWindow *nw, s32 *out_slot, NvMultiFence *out_fence);
extern "C" Result __wrap_nwindowDequeueBuffer(NWindow *nw, s32 *out_slot, NvMultiFence *out_fence)
{
    Result rc = 0;
    for (int attempt = 0; attempt < 100; attempt++)
    {
        rc = __real_nwindowDequeueBuffer(nw, out_slot, out_fence);
        if (R_SUCCEEDED(rc))
        {
            if (attempt != 0)
                fprintf(stderr, "nwindowDequeueBuffer: succeeded after %d retries\n", attempt);
            return rc;
        }

        if (attempt == 0)
            fprintf(stderr, "nwindowDequeueBuffer failed: 0x%X (module %u, description %u)\n", rc, R_MODULE(rc), R_DESCRIPTION(rc));
        svcSleepThread(1000000);
    }

    fprintf(stderr, "nwindowDequeueBuffer: giving up, 0x%X\n", rc);
    return rc;
}

// The graphics service keeps its records of our GPU memory in memory we lend it. libnx's 8 MB seem to hold about 2000 blocks:
// each texture is one, mapped three times. Soleanna needs 2080 (run77), and deko3d aborted while it loaded.
extern "C" { u32 __nx_nv_transfermem_size = 32 * 1024 * 1024; }

static std::atomic<uint32_t> g_gpuBlocks, g_gpuBlocksMost;
static std::atomic<uint64_t> g_gpuBlockBytes;

// Also wrapped: deko3d aborts when one of these fails and doesn't say which or why.
static Result ReportMapFailure(const char *what, Result rc)
{
    if (R_FAILED(rc))
    {
        fprintf(stderr, "%s failed: 0x%X; %u GPU blocks, %llu MB\n", what, rc, g_gpuBlocks.load(), (unsigned long long)(g_gpuBlockBytes >> 20));
        fflush(stderr);
    }
    return rc;
}

extern "C" Result __real_nvMapCreate(NvMap *m, void *cpu_addr, u32 size, u32 align, NvKind kind, bool is_cpu_cacheable);
extern "C" Result __wrap_nvMapCreate(NvMap *m, void *cpu_addr, u32 size, u32 align, NvKind kind, bool is_cpu_cacheable)
{
    return ReportMapFailure("nvMapCreate", __real_nvMapCreate(m, cpu_addr, size, align, kind, is_cpu_cacheable));
}

extern "C" Result __real_nvAddressSpaceMap(NvAddressSpace *a, u32 nvmap_handle, bool is_gpu_cacheable, NvKind kind, iova_t *iova_out);
extern "C" Result __wrap_nvAddressSpaceMap(NvAddressSpace *a, u32 nvmap_handle, bool is_gpu_cacheable, NvKind kind, iova_t *iova_out)
{
    return ReportMapFailure("nvAddressSpaceMap", __real_nvAddressSpaceMap(a, nvmap_handle, is_gpu_cacheable, kind, iova_out));
}

// Also wrapped: deko3d checks these to put a queue in the error state; the details go to stderr.txt.
extern "C" Result __real_nvGpuChannelGetErrorNotification(NvGpuChannel *c, NvNotification *notif);
extern "C" Result __wrap_nvGpuChannelGetErrorNotification(NvGpuChannel *c, NvNotification *notif)
{
    Result rc = __real_nvGpuChannelGetErrorNotification(c, notif);
    static uint32_t s_logged = 0;
    if (R_SUCCEEDED(rc) && notif->status != 0 && s_logged < 8)
    {
        s_logged++;
        fprintf(stderr, "nvgpu error notification: info32 %u (0x%X) info16 0x%X status 0x%X\n", notif->info32, notif->info32, notif->info16, notif->status);
    }
    return rc;
}

// The GPU ranges freed last, so a GPU page fault (use after free) can name what the address belonged to.
// shortcut: diagnosis of the crash while a level streams in, remove once it is explained.
struct FreedRange { uint64_t gpu; uint32_t size; uint32_t flags; uint64_t tick; };
static FreedRange g_freedRanges[8192];
static std::atomic<uint32_t> g_freedCount;

static void ReportFreedRanges(uint64_t address)
{
    const uint32_t count = g_freedCount, first = count > std::size(g_freedRanges) ? count - uint32_t(std::size(g_freedRanges)) : 0;
    const uint64_t now = armGetSystemTick();
    int found = 0;
    for (uint32_t i = count; i-- > first && found < 6;)
    {
        const FreedRange &r = g_freedRanges[i % std::size(g_freedRanges)];
        if (address >= r.gpu && address < r.gpu + r.size)
        {
            found++;
            fprintf(stderr, "  0x%llX: freed %.3f s ago, block 0x%llX + 0x%X, flags 0x%X (%u frees ago)\n", (unsigned long long)address,
                armTicksToNs(now - r.tick) / 1e9, (unsigned long long)r.gpu, r.size, r.flags, count - 1 - i);
        }
    }
    if (found == 0)
        fprintf(stderr, "  0x%llX: in none of the last %u freed blocks\n", (unsigned long long)address, count - first);
}

// Every live block, so a GPU page fault can show what is mapped around the address and which image
// descriptors point outside every block. shortcut: diagnosis of the Wave Ocean fault, remove once explained.
struct LiveBlock { uint32_t size; uint32_t descriptors; const uint8_t *cpu; };
static std::mutex g_liveMutex;
static std::map<uint64_t, LiveBlock> g_liveBlocks;

static const std::pair<const uint64_t, LiveBlock> *FindLive(uint64_t address)
{
    auto it = g_liveBlocks.upper_bound(address);
    if (it == g_liveBlocks.begin())
        return nullptr;
    --it;
    return address < it->first + it->second.size ? &*it : nullptr;
}

static void ReportLiveBlocks(uint64_t address)
{
    std::lock_guard lock(g_liveMutex);
    if (g_liveBlocks.empty())
        return;
    auto last = std::prev(g_liveBlocks.end());
    fprintf(stderr, "  live: %zu blocks, 0x%llX .. 0x%llX\n", g_liveBlocks.size(), (unsigned long long)g_liveBlocks.begin()->first,
        (unsigned long long)(last->first + last->second.size));
    auto it = g_liveBlocks.lower_bound(address);
    for (int i = 0; i < 3 && it != g_liveBlocks.begin(); i++)
        --it;
    for (int i = 0; i < 6 && it != g_liveBlocks.end(); i++, ++it)
        fprintf(stderr, "  live block 0x%llX + 0x%X (descriptors %u)\n", (unsigned long long)it->first, it->second.size, it->second.descriptors);

    // Maxwell TIC: word 1 = address bits 31..0, word 2 bits 15..0 = address bits 47..32.
    int bad = 0;
    for (const auto &[gpu, block] : g_liveBlocks)
    {
        for (uint32_t i = 0; i < block.descriptors && bad < 24; i++)
        {
            const uint32_t *w = reinterpret_cast<const uint32_t *>(block.cpu + i * 32);
            const uint64_t addr = w[1] | uint64_t(w[2] & 0xFFFF) << 32;
            if ((w[0] | w[1] | w[2]) == 0 || FindLive(addr) != nullptr)
                continue;
            bad++;
            fprintf(stderr, "  descriptor set 0x%llX [%u] -> 0x%llX in no live block: %08X %08X %08X %08X %08X %08X %08X %08X\n",
                (unsigned long long)gpu, i, (unsigned long long)addr, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
            ReportFreedRanges(addr);
        }
    }
    fprintf(stderr, "  image descriptors outside live blocks: %d%s\n", bad, bad >= 24 ? " (stopped)" : "");
}

namespace plume { void ReportGpuProgress(); }

extern "C" Result __real_nvGpuChannelGetErrorInfo(NvGpuChannel *c, NvError *error);
extern "C" Result __wrap_nvGpuChannelGetErrorInfo(NvGpuChannel *c, NvError *error)
{
    Result rc = __real_nvGpuChannelGetErrorInfo(c, error);
    static uint32_t s_logged = 0;
    if (s_logged < 8)
    {
        s_logged++;
        fprintf(stderr, "nvgpu error info (rc 0x%X): type %u info", rc, error->type);
        for (int i = 0; i < 8; i++)
            fprintf(stderr, " %08X", error->info[i]);
        fputc('\n', stderr);
        // The fault address is not documented: try the likely word pairs.
        for (int i = 0; i + 1 < 8; i++)
            if (error->info[i + 1] != 0 && error->info[i + 1] < 0x100)
                ReportFreedRanges(uint64_t(error->info[i + 1]) << 32 | error->info[i]);
        if (s_logged == 1)
        {
            ReportLiveBlocks(uint64_t(error->info[3]) << 32 | error->info[2]);
            plume::ReportGpuProgress();
        }
    }
    return rc;
}

// Also wrapped: every thread (std::thread and libnx ones) starts here; the watchdog dumps their stacks on a hang.
static constexpr uint32_t MaxTrackedThreads = 256;
static Handle g_switchThreads[MaxTrackedThreads];
static std::atomic<uint32_t> g_switchThreadCount;

extern "C" Result __real_threadStart(Thread *t);
extern "C" Result __wrap_threadStart(Thread *t)
{
    uint32_t i = g_switchThreadCount++;
    if (i < MaxTrackedThreads)
        g_switchThreads[i] = t->handle;

    // pthreads (every game thread) are created on the process's default core with only that core allowed, so the
    // whole game shared one core. Spread them over the application cores and let the kernel move them.
    // (Pinning the main thread alone to core 0 was tried in perf33: FPS slightly lower.)
    // Core 3 runs the system's own threads and is closed to most programs (the mask comes from the NPDM of whatever
    // hosts us: 0x7 under a retail game or the usual forwarder). When it is open, every thread but the main one may
    // also use it: the kernel moves a thread there only while cores 0-2 are busy. Unmeasured; set to false if the
    // frame time gets less even.
    static constexpr bool UseSystemCore = true;
    static u32 s_extraCores = 0;
    static const u32 s_cores = []
    {
        u64 mask = 0;
        svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
        const u32 cores = u32(mask) & 0x7;
        if (UseSystemCore && cores != 0)
            s_extraCores = u32(mask) & 0x8;
        s32 core;
        u64 affinity;
        if (cores != 0 && R_SUCCEEDED(svcGetThreadCoreMask(&core, &affinity, envGetMainThreadHandle())))
            fprintf(stderr, "cores: process mask 0x%X, main thread core %d mask 0x%llX -> 0x%X (rc 0x%X)\n", u32(mask), core,
                (unsigned long long)affinity, cores, svcSetThreadCoreMask(envGetMainThreadHandle(), core, cores));
        return cores;
    }();

    s32 core;
    u64 affinity;
    if (s_cores != 0 && R_SUCCEEDED(svcGetThreadCoreMask(&core, &affinity, t->handle)) && (affinity & (affinity - 1)) == 0)
    {
        s32 ideal = core;
        for (s32 n = 0, k = 0; n < 3; n++) // the i-th set bit of s_cores, round robin
            if (s_cores & (1u << n) && k++ == s32(i % __builtin_popcount(s_cores)))
                ideal = n;
        const u32 allowed = s_cores | s_extraCores;
        const Result rc = svcSetThreadCoreMask(t->handle, ideal, allowed);
        if (i < 64)
            fprintf(stderr, "thread %u: core %d mask 0x%llX -> core %d mask 0x%X (rc 0x%X)\n", i, core, (unsigned long long)affinity, ideal, allowed, rc);
    }

    return __real_threadStart(t);
}

bool SwitchIsMainThread()
{
    return threadGetCurHandle() == envGetMainThreadHandle();
}

// The watchdog's number for the calling thread (-1: main thread or untracked).
int SwitchCurrentThreadIndex()
{
    Handle self = threadGetCurHandle();
    uint32_t count = std::min<uint32_t>(g_switchThreadCount.load(), MaxTrackedThreads);
    for (uint32_t i = 0; i < count; i++)
    {
        if (g_switchThreads[i] == self)
            return int(i);
    }
    return -1;
}

extern "C" void SwitchLogContendedCriticalSection();
void SwitchFlushLog(); // os/switch/logger_switch.cpp
std::atomic<int> g_switchProfileStatus; // for the on-screen indicator (gpu/video.cpp): seconds left, -1 = saved, 0 = idle
bool g_switchClipPlaneEnabled; // the game's clip plane, set by gpu/video.cpp on the render thread
// temporary: ZL+ZR+right stick saves a series of frames, each drawn with one entry of DiagVariants, to diag/*.raw
std::atomic<bool> g_switchDiagRequest, g_switchDiagActive;
static std::atomic<uint32_t> g_diagVariant; // 20+: applyDiag
static constexpr uint8_t DiagVariants[] = { 0, 20, 21, 22, 23, 24, 25, 27, 29, 0 };
static constexpr uint32_t DiagRepeats = 3, DiagLatency = 5; // frames from setting a variant until it is presented, with margin

// Summed per frame in video.cpp, printed on the perf line.
extern std::atomic<uint32_t> g_switchDepthOnlyRestores, g_switchFxaaFrames, g_switchEndCopiesDropped, g_switchDroppedCopiesRead;
extern std::atomic<uint64_t> g_switchCpuFrameUs, g_switchRenderWaitUs, g_switchMainGuestWaitUs;
// Havok step (os/switch/physics_perf_switch.cpp).
extern std::atomic<uint64_t> g_switchPhysicsStepUs, g_switchPhysicsSlowestStepUs, g_switchPhysicsMilliSubsteps;
extern std::atomic<uint32_t> g_switchPhysicsSteps, g_switchPhysicsActiveIslands, g_switchPhysicsMostActiveIslands, g_switchPhysicsInactiveIslands;
void SwitchPrintJobStats(uint32_t frames);
void SwitchPrintPhaseStats(uint32_t frames);

namespace plume
{
    using namespace plume::deko3d;

    // DkQueue isn't thread-safe: the main thread acquires/presents while the render thread submits (Vulkan locks too).
    static std::recursive_mutex g_queueMutex;

    // Since the last perf line: the average hides short dips.
    static std::atomic<uint64_t> g_slowestFrame;
    static std::atomic<uint32_t> g_slowFrames;
    static std::atomic<uint64_t> g_lastPresent; // system tick, 0 before the first frame

    // GPU time of the finished frames, first to last command of the frame's main list.
    static std::atomic<uint64_t> g_gpuFrameNs, g_gpuSlowestFrameNs;
    static std::atomic<uint32_t> g_gpuFrames;

    // Hang diagnostics: blocking GPU calls count entries and exits; a watchdog reports to stderr.txt which ones a
    // thread is stuck in when no frame has been presented for a while (none: the hang is outside the GPU backend).
    enum DkOp { DkOp_Acquire, DkOp_Present, DkOp_Submit, DkOp_FenceWait, DkOp_WaitIdle, DkOp_Count };
    static const char *const DkOpNames[DkOp_Count] = { "acquire", "present", "submit", "fence wait", "wait idle" };
    static std::atomic<uint32_t> g_dkOpIn[DkOp_Count], g_dkOpOut[DkOp_Count];
    static std::atomic<uint64_t> g_dkOpTicks[DkOp_Count]; // time spent inside, for the perf line

    struct DkOpScope
    {
        DkOp op;
        uint64_t start = armGetSystemTick();
        explicit DkOpScope(DkOp op) : op(op) { g_dkOpIn[op]++; }
        ~DkOpScope()
        {
            g_dkOpTicks[op] += armGetSystemTick() - start;
            g_dkOpOut[op]++;
        }
    };


    // Pauses a thread and logs its call stack as module offsets, for addr2line: the watchdog's answer to "stuck,
    // but not in a GPU wait or an atomic wait". Exited threads fail to pause and are skipped.
    static void LogThreadStack(Handle thread, const char *label)
    {
        uint64_t moduleBase = uint64_t(_start);
        if (R_FAILED(svcSetThreadActivity(thread, ThreadActivity_Paused)))
            return;

        svcSleepThread(1000000);
        ThreadContext context{};
        Result rc = svcGetThreadContext3(&context, thread);
        if (R_SUCCEEDED(rc))
        {
            fprintf(stderr, "watchdog: %s pc +0x%llx lr +0x%llx, frames:", label, (unsigned long long)(context.pc.x - moduleBase),
                (unsigned long long)(context.lr - moduleBase));
            // Frame records: [fp] = caller's fp, [fp + 8] = return address. Stop at anything outside the stack.
            uint64_t fp = context.fp;
            for (int i = 0; i < 24 && fp != 0 && (fp & 0xF) == 0 && fp >= context.sp && fp - context.sp < 0x1000000; i++)
            {
                const uint64_t *record = reinterpret_cast<const uint64_t *>(fp);
                fprintf(stderr, " +0x%llx", (unsigned long long)(record[1] - moduleBase));
                if (record[0] <= fp)
                    break;
                fp = record[0];
            }
            fputc('\n', stderr);
        }
        else
        {
            fprintf(stderr, "watchdog: svcGetThreadContext3 failed: 0x%X\n", rc);
        }

        svcSetThreadActivity(thread, ThreadActivity_Runnable);
    }

    static void LogAllThreadStacks()
    {
        LogThreadStack(envGetMainThreadHandle(), "main thread");
        uint32_t count = std::min<uint32_t>(g_switchThreadCount.load(), MaxTrackedThreads);
        Handle self = threadGetCurHandle();
        for (uint32_t i = 0; i < count; i++)
        {
            if (g_switchThreads[i] == self)
                continue;

            char label[32];
            snprintf(label, sizeof(label), "thread %u", i);
            LogThreadStack(g_switchThreads[i], label);
        }
    }

    // Raises the CPU and GPU to clocks Nintendo itself uses (CPU boost mode, handheld GPU maximum); never lowers them.
    // The system drops them again after sleep, so it's re-checked every second, but only re-applied a few times: a
    // sys-clk profile with other values has to win.
    static uint32_t g_clockMHz[3]; // cpu, gpu, memory; for the perf line

    static void RaiseClocks()
    {
        struct Module { PcvModuleId id; uint32_t hz; const char *name; ClkrstSession session; bool open; int raises; };
        static Module s_modules[] = { { PcvModuleId_CpuBus, 1785000000, "cpu" }, { PcvModuleId_GPU, 460800000, "gpu" }, { PcvModuleId_EMC, 0, "memory" } }; // memory: only read
        static Result s_init = clkrstInitialize();
        static bool s_reported = false;
        if (R_FAILED(s_init))
        {
            if (!s_reported)
                fprintf(stderr, "clocks: clkrstInitialize failed: 0x%X\n", s_init);
            s_reported = true;
            return;
        }

        for (Module &m : s_modules)
        {
            uint32_t hz = 0;
            Result rc = m.open ? 0 : clkrstOpenSession(&m.session, m.id, 3);
            m.open = R_SUCCEEDED(rc);
            if (m.open)
                rc = clkrstGetClockRate(&m.session, &hz);
            g_clockMHz[&m - s_modules] = hz / 1000000;
            if (m.raises >= 5 || (R_SUCCEEDED(rc) && hz >= m.hz))
                continue;
            if (R_SUCCEEDED(rc))
                rc = clkrstSetClockRate(&m.session, m.hz);

            m.raises++;
            fprintf(stderr, "clocks: %s %u -> %u MHz: 0x%X\n", m.name, hz / 1000000, m.hz / 1000000, rc);
        }
    }

    // Sampling profiler (ZL+ZR+L+R for a second): for 10 s, every 10 ms, the call stack of every thread goes to
    // profile.bin as module offsets. Decode with toolchains/switch_profile.pl.
    // Frames that take too long are recorded the same way without asking, into hitches.bin: sample = hitch * 1000 + n.
    static std::atomic<bool> g_profileRequest;

    static bool DiagnosticsEnabled()
    {
#ifdef MARATHON_SWITCH_PGO_GENERATE
        return true; // the profile of this build is written by the same buttons
#else
        return Config::Diagnostics;
#endif
    }

    static std::atomic<bool> g_gpuProfileRequest; // the next frame's command list times every draw (see profileMark)

#ifdef MARATHON_SWITCH_PGO_GENERATE
}
bool SwitchWritePgo(const char* path); // os/switch/pgo_switch.cpp
namespace plume
{
#endif
    static void ProfilerMain(void *)
    {
        static constexpr uint32_t Frames = 14, Samples = 1000;
        struct Record { uint32_t sample, thread, pc, frames[Frames]; };
        const uint64_t moduleBase = uint64_t(_start);
        static uint64_t s_stackEnd[MaxTrackedThreads + 1];

        const auto capture = [&](std::vector<Record> &records, uint32_t sample)
        {
            uint32_t count = std::min<uint32_t>(g_switchThreadCount.load(), MaxTrackedThreads);
            for (uint32_t i = 0; i <= count && records.size() < records.capacity(); i++)
            {
                Handle thread = i == count ? envGetMainThreadHandle() : g_switchThreads[i];
                if (thread == threadGetCurHandle() || R_FAILED(svcSetThreadActivity(thread, ThreadActivity_Paused)))
                    continue;

                ThreadContext context{};
                if (R_SUCCEEDED(svcGetThreadContext3(&context, thread)))
                {
                    Record r { sample, i == count ? ~0u : i, uint32_t(context.pc.x - moduleBase) };
                    // Stay inside the mapped stack: the frame pointer is garbage in code built without one. A thread that
                    // has not started (or has just ended) has sp and fp 0: nothing readable there, so no stack (run61).
                    uint64_t &end = s_stackEnd[i == count ? MaxTrackedThreads : i];
                    MemoryInfo info{};
                    u32 pageInfo = 0;
                    if ((context.sp >= end || end - context.sp > 0x1000000) && R_SUCCEEDED(svcQueryMemory(&info, &pageInfo, context.sp)))
                        end = (info.perm & Perm_R) != 0 ? info.addr + info.size : 0;

                    r.frames[0] = uint32_t(context.lr - moduleBase);
                    uint64_t fp = context.fp;
                    for (uint32_t f = 1; f < Frames && (fp & 7) == 0 && fp >= context.sp && fp + 16 <= end; f++)
                    {
                        const uint64_t *record = reinterpret_cast<const uint64_t *>(fp);
                        r.frames[f] = uint32_t(record[1] - moduleBase);
                        if (record[0] <= fp)
                            break;
                        fp = record[0];
                    }
                    records.push_back(r);
                }
                svcSetThreadActivity(thread, ThreadActivity_Runnable);
            }
        };

        while (true)
        {
            svcSleepThread(4000000);

            static constexpr uint64_t HitchNs = 20000000;
            static std::vector<Record> s_hitch;
            static uint32_t s_hitchCount = 0, s_hitchSamples = 0;
            const uint64_t lastPresent = g_lastPresent;
            if (lastPresent != 0 && armTicksToNs(armGetSystemTick() - lastPresent) > HitchNs)
            {
                // shortcut: 100 samples a hitch and 600 hitches a run, enough to name the cause; raise them for long loads.
                s_hitch.reserve(100 * 48);
                if (s_hitchCount < 600 && s_hitchSamples < 100)
                    capture(s_hitch, s_hitchCount * 1000 + s_hitchSamples++);
            }
            else if (s_hitchSamples != 0 && s_hitchSamples < 3)
            {
                // Under ~30 ms: in a place that runs at 40 FPS every frame is one, and they used up the limit.
                s_hitch.clear();
                s_hitchSamples = 0;
            }
            else if (s_hitchSamples != 0)
            {
                if (FILE *file = fopen("sdmc:/switch/MarathonRecomp/hitches.bin", s_hitchCount == 0 ? "wb" : "ab"))
                {
                    fwrite(s_hitch.data(), sizeof(Record), s_hitch.size(), file);
                    fclose(file);
                }
                s_hitch.clear();
                s_hitchCount++;
                s_hitchSamples = 0;
            }

            if (!g_profileRequest.exchange(false))
                continue;

#ifdef MARATHON_SWITCH_PGO_GENERATE
            // This build is for the compiler's profile only; every save replaces the file with the counts since the start.
            g_switchProfileStatus = 10;
            g_switchProfileStatus = SwitchWritePgo("sdmc:/switch/MarathonRecomp/pgo.bin") ? -1 : 0;
            svcSleepThread(3000000000ull);
            g_switchProfileStatus = 0;
            g_profileRequest = false;
            continue;
#endif

            static uint32_t s_profileCount = 0;
            g_switchProfileStatus = Samples / 100;
            g_gpuProfileRequest = true;
            uint64_t profileStart = armGetSystemTick();
            std::vector<Record> records;
            records.reserve(Samples * 48);
            for (uint32_t sample = 0; sample < Samples && armTicksToNs(armGetSystemTick() - profileStart) < 10000000000ull; sample++)
            {
                capture(records, s_profileCount * Samples + sample);
                svcSleepThread(10000000);
                g_switchProfileStatus = std::max(1, 10 - int(armTicksToNs(armGetSystemTick() - profileStart) / 1000000000));
            }

            // Every profile of a run is kept, told apart by sample / 1000 (like hitches).
            if (FILE *file = fopen("sdmc:/switch/MarathonRecomp/profile.bin", s_profileCount == 0 ? "wb" : "ab"))
            {
                fwrite(records.data(), sizeof(Record), records.size(), file);
                fclose(file);
            }
            fprintf(stderr, "profile: %zu stacks written, number %u\n", records.size(), s_profileCount++);
            g_switchProfileStatus = -1;
            svcSleepThread(3000000000ull);
            g_switchProfileStatus = 0;
            g_profileRequest = false; // buttons still held: not a new request
        }
    }

    static void GpuWatchdogMain(void *)
    {
        uint32_t lastPresents = 0, stalledSeconds = 0;
        uint32_t perfPresents = 0, perfSeconds = 0;
        uint64_t perfTicks[DkOp_Count]{}, perfStart = armGetSystemTick();
        PadState pad;
        padInitializeDefault(&pad);
        while (true)
        {
            svcSleepThread(1000000000ull);

            padUpdate(&pad);
            const u64 buttons = DiagnosticsEnabled() ? padGetButtons(&pad) : 0;
            const u64 combo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_L | HidNpadButton_R;
            if ((buttons & combo) == combo)
                g_profileRequest = true;

            const u64 diagCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_StickR;
            if ((buttons & diagCombo) == diagCombo)
                g_switchDiagRequest = true;

            SwitchFlushLog();
            RaiseClocks();

            if (++perfSeconds == 5)
            {
                uint32_t frames = g_dkOpOut[DkOp_Present] - perfPresents;
                // Taken together with the frame count: printing to the card takes time, and frames keep coming.
                const uint64_t perfEnd = armGetSystemTick();
                double seconds = armTicksToNs(perfEnd - perfStart) / 1e9;
                fprintf(stderr, "perf: %.1f fps; cpu %u gpu %u memory %u MHz; ms per frame in:", frames / seconds, g_clockMHz[0], g_clockMHz[1], g_clockMHz[2]);
                for (int op = 0; op < DkOp_Count; op++)
                {
                    uint64_t ticks = g_dkOpTicks[op];
                    fprintf(stderr, " %s %.1f", DkOpNames[op], frames ? armTicksToNs(ticks - perfTicks[op]) / 1e6 / frames : 0.0);
                    perfTicks[op] = ticks;
                }
                fprintf(stderr, "; slowest frame %.1f ms, %u over 20 ms", armTicksToNs(g_slowestFrame.exchange(0)) / 1e6, g_slowFrames.exchange(0));
                if (const uint32_t gpuFrames = g_gpuFrames.exchange(0))
                {
                    fprintf(stderr, "; gpu frame %.1f (most %.1f) ms, %u depth only restores, %u fxaa, %u end copies dropped (%u read later)", g_gpuFrameNs.exchange(0) / 1e6 / gpuFrames, g_gpuSlowestFrameNs.exchange(0) / 1e6, g_switchDepthOnlyRestores.exchange(0),
                        g_switchFxaaFrames.exchange(0), g_switchEndCopiesDropped.exchange(0), g_switchDroppedCopiesRead.exchange(0));
                }
                fprintf(stderr, "; %u GPU blocks (most %u), %llu MB", g_gpuBlocks.load(), g_gpuBlocksMost.load(), (unsigned long long)(g_gpuBlockBytes >> 20));
                // Game CPU frame (main thread, without present/limiter), main waiting for the render thread.
                if (frames)
                    fprintf(stderr, "; main %.1f (of it waiting on game jobs %.1f) render wait %.1f ms", g_switchCpuFrameUs.exchange(0) / 1e3 / frames,
                        g_switchMainGuestWaitUs.exchange(0) / 1e3 / frames, g_switchRenderWaitUs.exchange(0) / 1e3 / frames);
                // Havok: ms per frame, stepDeltaTime calls per frame (1 = one per game frame) and the fixed-size
                // steps they run inside, then per call.
                if (const uint32_t steps = g_switchPhysicsSteps.exchange(0); frames && steps)
                {
                    fprintf(stderr, "; physics %.1f ms in %.2f calls (%.2f Havok steps) per frame, slowest call %.1f ms, islands active %.0f (most %u) asleep %.0f",
                        g_switchPhysicsStepUs.exchange(0) / 1e3 / frames, double(steps) / frames, g_switchPhysicsMilliSubsteps.exchange(0) / 1e3 / frames,
                        g_switchPhysicsSlowestStepUs.exchange(0) / 1e3,
                        double(g_switchPhysicsActiveIslands.exchange(0)) / steps, g_switchPhysicsMostActiveIslands.exchange(0),
                        double(g_switchPhysicsInactiveIslands.exchange(0)) / steps);
                }
                fputc('\n', stderr);
                SwitchPrintPhaseStats(frames);
                SwitchPrintJobStats(frames);
                perfPresents += frames;
                perfSeconds = 0;
                perfStart = perfEnd;
            }

            uint32_t presents = g_dkOpOut[DkOp_Present];
            if (presents != lastPresents)
            {
                lastPresents = presents;
                stalledSeconds = 0;
                continue;
            }

            if (++stalledSeconds != 5)
                continue;

            fprintf(stderr, "watchdog: no frame presented for 5 s (%u so far); inside:", presents);
            bool any = false;
            for (int op = 0; op < DkOp_Count; op++)
            {
                uint32_t inside = g_dkOpIn[op] - g_dkOpOut[op];
                if (inside != 0)
                {
                    fprintf(stderr, " %s x%u", DkOpNames[op], inside);
                    any = true;
                }
            }
            fprintf(stderr, any ? "\n" : " nothing (not a GPU wait)\n");
            for (auto *site = atomic_wait::Site::Head().load(); site != nullptr; site = site->next)
            {
                if (int waiting = site->waiting.load())
                    fprintf(stderr, "watchdog:   %d waiting at %s\n", waiting, site->name);
            }
            SwitchLogContendedCriticalSection();
            LogAllThreadStacks();
        }
    }

    static void StartGpuWatchdog()
    {
        // A libnx thread: std::thread failed here and took device creation down with it (exit, no crash report).
        static Thread s_thread;
        if (R_SUCCEEDED(threadCreate(&s_thread, GpuWatchdogMain, nullptr, nullptr, 0x10000, 0x2C, -2)))
            threadStart(&s_thread);
        else
            fprintf(stderr, "watchdog: thread not created\n");

        if (!DiagnosticsEnabled())
            return;

        // Above the main thread's priority and on another core, or it would only ever see that thread asleep.
        static Thread s_profiler;
        if (R_SUCCEEDED(threadCreate(&s_profiler, ProfilerMain, nullptr, nullptr, 0x10000, 0x2B, 2)))
            threadStart(&s_profiler);
        else
            fprintf(stderr, "profiler: thread not created\n");
    }

    // shortcut: debug aid, off by default. On: every submit is waited for, and when it leaves the queue in the error
    // state the last commands recorded (with a fence after each) go to stderr.txt. It serializes the GPU.
    static constexpr bool ValidateSubmits = false;

    static constexpr uint32_t AlignUp(uint32_t value, uint32_t alignment)
    {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    // A dedicated memory block, optionally over-allocated so the payload can start at `alignment`.
    struct Deko3DMemory
    {
        DkMemBlock block = nullptr;
        uint32_t offset = 0;

        bool allocate(DkDevice device, uint64_t size, uint32_t alignment, uint32_t flags)
        {
            alignment = std::max<uint32_t>(alignment, 1);
            uint64_t blockSize = AlignUp(uint32_t(size + (alignment > DK_MEMBLOCK_ALIGNMENT ? alignment : 0)), DK_MEMBLOCK_ALIGNMENT);
            if (blockSize == 0 || blockSize > UINT32_MAX)
                return false;

            DkMemBlockMaker maker;
            dkMemBlockMakerDefaults(&maker, device, uint32_t(blockSize));
            maker.flags = flags;
            this->flags = flags;
            block = dkMemBlockCreate(&maker);
            if (block == nullptr)
                return false;

            g_gpuBlockBytes += blockSize;
            const uint32_t blocks = ++g_gpuBlocks;
            for (uint32_t most = g_gpuBlocksMost; blocks > most && !g_gpuBlocksMost.compare_exchange_strong(most, blocks);) { }

            DkGpuAddr addr = dkMemBlockGetGpuAddr(block);
            offset = uint32_t(((addr + alignment - 1) & ~DkGpuAddr(alignment - 1)) - addr);
            {
                std::lock_guard lock(g_liveMutex);
                g_liveBlocks[addr] = { uint32_t(blockSize), 0, static_cast<const uint8_t *>(dkMemBlockGetCpuAddr(block)) };
            }
            return true;
        }

        uint32_t flags = 0;
        DkGpuAddr imageGpu = 0; // images are mapped at a separate per-kind GPU address (deko3d getGpuAddrForImage)

        void trackImage(DkGpuAddr addr)
        {
            imageGpu = addr;
            std::lock_guard lock(g_liveMutex);
            g_liveBlocks[addr] = { dkMemBlockGetSize(block), 0, nullptr };
        }

        void release()
        {
            if (block != nullptr)
            {
                g_gpuBlocks--;
                g_gpuBlockBytes -= dkMemBlockGetSize(block);
                const uint32_t i = g_freedCount++;
                g_freedRanges[i % std::size(g_freedRanges)] = { dkMemBlockGetGpuAddr(block), dkMemBlockGetSize(block), flags, armGetSystemTick() };
                if (imageGpu != 0)
                {
                    const uint32_t j = g_freedCount++;
                    g_freedRanges[j % std::size(g_freedRanges)] = { imageGpu, dkMemBlockGetSize(block), flags | 0x80000000, armGetSystemTick() };
                }
                {
                    std::lock_guard lock(g_liveMutex);
                    g_liveBlocks.erase(dkMemBlockGetGpuAddr(block));
                    if (imageGpu != 0)
                        g_liveBlocks.erase(imageGpu);
                }
                imageGpu = 0;
                dkMemBlockDestroy(block);
            }

            block = nullptr;
        }

        DkGpuAddr gpuAddr() const { return dkMemBlockGetGpuAddr(block) + offset; }
        uint8_t *cpuAddr() const { return static_cast<uint8_t *>(dkMemBlockGetCpuAddr(block)) + offset; }
    };

    struct Deko3DDevice;

    // Buffer.

    struct Deko3DBufferFormattedView : RenderBufferFormattedView
    {
        RenderFormat format;
        explicit Deko3DBufferFormattedView(RenderFormat format) : format(format) { }
    };

    struct Deko3DBuffer : RenderBuffer
    {
        Deko3DMemory memory;
        RenderBufferDesc desc;

        Deko3DBuffer(DkDevice device, const RenderBufferDesc &desc) : desc(desc)
        {
            // UMA: every heap is CPU visible. Readback is CPU cached so reads are fast.
            uint32_t cpu = (desc.heapType == RenderHeapType::READBACK) ? DkMemBlockFlags_CpuCached : DkMemBlockFlags_CpuUncached;
            if (!memory.allocate(device, std::max<uint64_t>(desc.size, 1), DK_UNIFORM_BUF_ALIGNMENT, cpu | DkMemBlockFlags_GpuCached))
                fprintf(stderr, "deko3d: buffer allocation of %llu bytes failed\n", (unsigned long long)desc.size);
        }

        ~Deko3DBuffer() override { memory.release(); }

        void *map(uint32_t, const RenderRange *) override
        {
            if (desc.heapType == RenderHeapType::READBACK)
                dkMemBlockFlushCpuCache(memory.block, memory.offset, uint32_t(desc.size));

            return memory.cpuAddr();
        }

        void unmap(uint32_t, const RenderRange *) override
        {
            if (desc.heapType == RenderHeapType::READBACK)
                dkMemBlockFlushCpuCache(memory.block, memory.offset, uint32_t(desc.size));
        }

        std::unique_ptr<RenderBufferFormattedView> createBufferFormattedView(RenderFormat format) override
        {
            return std::make_unique<Deko3DBufferFormattedView>(format);
        }

        std::string name; // guest shaders: "file:hash" (deko3d fault trace)
        void setName(const std::string &n) override { name = n; }
        uint64_t getDeviceAddress() const override { return memory.gpuAddr(); }
    };

    static DkGpuAddr ToGpuAddr(const RenderBufferReference &ref)
    {
        return ref.ref != nullptr ? static_cast<const Deko3DBuffer *>(ref.ref)->memory.gpuAddr() + ref.offset : 0;
    }

    // Texture.

    struct Deko3DTextureView : RenderTextureView
    {
        DkImageView view;
        uint32_t width = 0, height = 0; // of the viewed mip: framebuffers may get only the view
    };

    struct Deko3DTexture : RenderTexture
    {
        Deko3DMemory memory;
        DkImageLayout layout;
        DkImage image;
        DkImageType type = DkImageType_2D;
        RenderTextureDesc desc;
        FormatInfo format;

        Deko3DTexture() = default;

        Deko3DTexture(DkDevice device, const RenderTextureDesc &desc, uint32_t extraFlags = 0, uint32_t extraMemFlags = 0) : desc(desc)
        {
            format = GetFormatInfo(desc.format);
            bool cube = (desc.flags & RenderTextureFlag::CUBE) != 0;
            bool msaa = desc.multisampling.sampleCount > RenderSampleCount::COUNT_1;

            switch (desc.dimension)
            {
            case RenderTextureDimension::TEXTURE_1D:
                type = desc.arraySize > 1 ? DkImageType_1DArray : DkImageType_1D;
                break;
            case RenderTextureDimension::TEXTURE_3D:
                type = DkImageType_3D;
                break;
            default:
                if (cube)
                    type = desc.arraySize > 6 ? DkImageType_CubemapArray : DkImageType_Cubemap;
                else if (msaa)
                    type = desc.arraySize > 1 ? DkImageType_2DMSArray : DkImageType_2DMS;
                else
                    type = desc.arraySize > 1 ? DkImageType_2DArray : DkImageType_2D;
                break;
            }

            uint32_t flags = DkImageFlags_BlockLinear | extraFlags;
            if (desc.flags & (RenderTextureFlag::RENDER_TARGET | RenderTextureFlag::DEPTH_TARGET))
                flags |= DkImageFlags_UsageRender | DkImageFlags_HwCompression; // color/depth compression: far less memory traffic
            else if (!format.depth)
                flags |= DkImageFlags_Usage2DEngine;

            if (desc.flags & (RenderTextureFlag::UNORDERED_ACCESS | RenderTextureFlag::STORAGE))
                flags |= DkImageFlags_UsageLoadStore;

            DkImageLayoutMaker maker;
            dkImageLayoutMakerDefaults(&maker, device);
            maker.type = type;
            maker.flags = flags;
            maker.format = format.image;
            maker.msMode = ToMsMode(desc.multisampling.sampleCount);
            maker.dimensions[0] = std::max(desc.width, 1u);
            maker.dimensions[1] = std::max(desc.height, 1u);
            // Arrays and cube maps take their layer count in the third dimension.
            maker.dimensions[2] = (type == DkImageType_3D) ? std::max(desc.depth, 1u) : std::max(desc.arraySize, 1u);
            maker.mipLevels = std::max(desc.mipLevels, 1u);
            dkImageLayoutInitialize(&layout, &maker);

            if (!memory.allocate(device, dkImageLayoutGetSize(&layout), dkImageLayoutGetAlignment(&layout), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image | extraMemFlags))
            {
                fprintf(stderr, "deko3d: texture allocation failed (%ux%u)\n", desc.width, desc.height);
                return;
            }

            dkImageInitialize(&image, &layout, memory.block, memory.offset);
            memory.trackImage(dkImageGetGpuAddr(&image));
        }

        ~Deko3DTexture() override { memory.release(); }

        DkImageView makeView(uint32_t mip = 0, uint32_t mipCount = 0, uint32_t layer = 0, uint32_t layerCount = 0) const
        {
            DkImageView view;
            dkImageViewDefaults(&view, &image);
            view.mipLevelOffset = uint8_t(mip);
            view.mipLevelCount = uint8_t(mipCount);
            view.layerOffset = uint16_t(layer);
            view.layerCount = uint16_t(layerCount);
            return view;
        }

        std::unique_ptr<RenderTextureView> createTextureView(const RenderTextureViewDesc &viewDesc) const override
        {
            auto view = std::make_unique<Deko3DTextureView>();
            view->view = makeView(viewDesc.mipSlice, viewDesc.mipLevels == UINT32_MAX ? 0 : viewDesc.mipLevels,
                viewDesc.arrayIndex, viewDesc.arraySize == UINT32_MAX ? 0 : viewDesc.arraySize);

            view->width = std::max(desc.width >> viewDesc.mipSlice, 1u);
            view->height = std::max(desc.height >> viewDesc.mipSlice, 1u);

            if (viewDesc.format != RenderFormat::UNKNOWN && viewDesc.format != desc.format)
                view->view.format = GetFormatInfo(viewDesc.format).image;

            switch (viewDesc.dimension)
            {
            case RenderTextureViewDimension::TEXTURE_1D: view->view.type = DkImageType_1D; break;
            case RenderTextureViewDimension::TEXTURE_2D: view->view.type = (type == DkImageType_2DArray && std::min(viewDesc.arraySize, desc.arraySize - viewDesc.arrayIndex) > 1) ? DkImageType_2DArray : (type == DkImageType_2DMS ? DkImageType_2DMS : DkImageType_2D); break;
            case RenderTextureViewDimension::TEXTURE_3D: view->view.type = DkImageType_3D; break;
            case RenderTextureViewDimension::TEXTURE_CUBE: view->view.type = DkImageType_Cubemap; break;
            default: break;
            }

            const RenderComponentMapping &m = viewDesc.componentMapping;
            view->view.swizzle[0] = ToSwizzle(m.r, DkImageSwizzle_Red);
            view->view.swizzle[1] = ToSwizzle(m.g, DkImageSwizzle_Green);
            view->view.swizzle[2] = ToSwizzle(m.b, DkImageSwizzle_Blue);
            view->view.swizzle[3] = ToSwizzle(m.a, DkImageSwizzle_Alpha);
            return view;
        }

        std::string name; // guest shaders: "file:hash" (deko3d fault trace)
        void setName(const std::string &n) override { name = n; }
    };

    // Small objects.

    struct Deko3DSampler : RenderSampler
    {
        DkSampler sampler;

        explicit Deko3DSampler(const RenderSamplerDesc &desc)
        {
            dkSamplerDefaults(&sampler);
            sampler.minFilter = ToFilter(desc.minFilter);
            sampler.magFilter = ToFilter(desc.magFilter);
            sampler.mipFilter = ToMipFilter(desc.mipmapMode);
            sampler.wrapMode[0] = ToWrapMode(desc.addressU);
            sampler.wrapMode[1] = ToWrapMode(desc.addressV);
            sampler.wrapMode[2] = ToWrapMode(desc.addressW);
            sampler.lodClampMin = desc.minLOD;
            sampler.lodClampMax = std::min(desc.maxLOD, 1000.0f);
            sampler.lodBias = desc.mipLODBias;
            sampler.compareEnable = desc.comparisonEnabled;
            sampler.compareOp = ToCompareOp(desc.comparisonFunc);
            sampler.maxAnisotropy = desc.anisotropyEnabled ? float(std::min(desc.maxAnisotropy, 16u)) : 1.0f;

            float border[4];
            ToBorderColor(desc.borderColor, border);
            for (int i = 0; i < 4; i++)
                sampler.borderColor[i].value_f = border[i];
        }
    };

    struct Deko3DShader : RenderShader
    {
        // Shared with the pipelines that use it: they outlive the shader object (as Vulkan pipelines outlive modules).
        std::shared_ptr<Deko3DMemory> code { new Deko3DMemory(), [](Deko3DMemory *m) { m->release(); delete m; } };
        DkShader shader {};
        bool valid = false;
        DkStage stage = DkStage_Vertex;
        std::unique_ptr<Deko3DShader> depthOnly; // vertex shaders of the game, see plume_deko3d_shader.h

        // DKSH layout (see deko3d's sample framework): header, control section, then code.
        struct DkshHeader
        {
            uint32_t magic, headerSize, controlSize, codeSize, programsOffset, programCount;
        };

        static constexpr uint32_t DkshMagic = 0x48534B44; // "DKSH"

        uint8_t vertexInputRemap[MaxVertexInputs];

        Deko3DShader(DkDevice device, const void *data, uint64_t size)
        {
            // Identity unless the converter compacted the inputs.
            for (uint32_t i = 0; i < MaxVertexInputs; i++)
                vertexInputRemap[i] = uint8_t(i);

            uint64_t dkshSize = size;
            const void *dksh = data;
            if (data != nullptr && size >= sizeof(DkshWrapperHeader) && *static_cast<const uint32_t *>(data) == DkshWrapperMagic)
            {
                DkshWrapperHeader wrapper;
                memcpy(&wrapper, data, sizeof(wrapper));
                memcpy(vertexInputRemap, wrapper.vertexInputRemap, sizeof(vertexInputRemap));
                dksh = static_cast<const uint8_t *>(data) + sizeof(wrapper);
                dkshSize = std::min<uint64_t>(wrapper.dkshSize, size - sizeof(wrapper));
                if (const uint64_t rest = size - sizeof(wrapper) - dkshSize; rest > sizeof(wrapper))
                    depthOnly = std::make_unique<Deko3DShader>(device, static_cast<const uint8_t *>(dksh) + dkshSize, rest);
            }

            if (dksh == nullptr || dkshSize < sizeof(DkshHeader))
            {
                fprintf(stderr, "deko3d: shader is not DKSH (%llu bytes)\n", (unsigned long long)size);
                return;
            }

            DkshHeader header;
            memcpy(&header, dksh, sizeof(header));
            if (header.magic != DkshMagic || uint64_t(header.controlSize) + header.codeSize > dkshSize)
                return;

            // The GPU prefetches past the end of a program: the last DK_SHADER_CODE_UNUSABLE_SIZE bytes of a code block
            // must not hold code, or the prefetch runs into unmapped memory (MMU fault).
            if (!code->allocate(device, header.codeSize + DK_SHADER_CODE_UNUSABLE_SIZE, DK_SHADER_CODE_ALIGNMENT, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code))
                return;

            memcpy(code->cpuAddr(), static_cast<const uint8_t *>(dksh) + header.controlSize, header.codeSize);

            DkShaderMaker maker;
            dkShaderMakerDefaults(&maker, code->block, code->offset);
            maker.control = dksh;
            maker.programId = 0;
            dkShaderInitialize(&shader, &maker);
            stage = dkShaderGetStage(&shader);
            valid = dkShaderIsValid(&shader);
        }

        ~Deko3DShader() override = default;
        std::string name; // guest shaders: "file:hash" (deko3d fault trace)
        void setName(const std::string &n) override
        {
            name = n;
            if (depthOnly != nullptr)
                depthOnly->name = n;
        }
    };

    struct Deko3DPipelineLayout : RenderPipelineLayout
    {
        std::vector<RenderPushConstantRange> pushConstantRanges;

        explicit Deko3DPipelineLayout(const RenderPipelineLayoutDesc &desc)
            : pushConstantRanges(desc.pushConstantRanges, desc.pushConstantRanges + desc.pushConstantRangesCount) { }
    };

    // A texture set is a deko3d image descriptor set and a sampler set a sampler descriptor set, both indexed by
    // descriptor index, so shaders address them with bindless handles (index | sampler << 20). Buffer sets
    // (the conditional survey buffer) bind as SSBOs.
    struct Deko3DDescriptorSet : RenderDescriptorSet
    {
        enum class Kind { Buffer, Texture, Sampler };

        Kind kind = Kind::Buffer;
        uint32_t count = 0;
        Deko3DMemory memory; // DkImageDescriptor[count] or DkSamplerDescriptor[count]
        DkBufExtents buffer {};
        mutable bool dirty = true;

        Deko3DDescriptorSet(DkDevice device, const RenderDescriptorSetDesc &desc)
        {
            for (uint32_t i = 0; i < desc.descriptorRangesCount; i++)
            {
                const RenderDescriptorRange &range = desc.descriptorRanges[i];
                count = std::max(count, range.binding + range.count);
                if (range.type == RenderDescriptorRangeType::TEXTURE || range.type == RenderDescriptorRangeType::READ_WRITE_TEXTURE)
                    kind = Kind::Texture;
                else if (range.type == RenderDescriptorRangeType::SAMPLER)
                    kind = Kind::Sampler;
            }

            if (desc.lastRangeIsBoundless && desc.descriptorRangesCount > 0)
                count = std::max(count, desc.descriptorRanges[desc.descriptorRangesCount - 1].binding + desc.boundlessRangeSize);

            if (kind != Kind::Buffer && count > 0)
            {
                // Same size for both descriptor kinds (32 bytes); zeroed entries read as null.
                static_assert(sizeof(DkImageDescriptor) == sizeof(DkSamplerDescriptor));
                memory.allocate(device, uint64_t(count) * sizeof(DkImageDescriptor), DK_IMAGE_DESCRIPTOR_ALIGNMENT,
                    DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_ZeroFillInit);
                if (kind == Kind::Texture && memory.block != nullptr)
                {
                    std::lock_guard lock(g_liveMutex);
                    LiveBlock &live = g_liveBlocks[dkMemBlockGetGpuAddr(memory.block)];
                    live.descriptors = count;
                    live.cpu = memory.cpuAddr();
                }
            }
        }

        ~Deko3DDescriptorSet() override { memory.release(); }

        void setBuffer(uint32_t index, const RenderBuffer *renderBuffer, uint64_t size, const RenderBufferStructuredView *, const RenderBufferFormattedView *) override
        {
            auto *b = static_cast<const Deko3DBuffer *>(renderBuffer);
            if (index == 0 && b != nullptr)
                buffer = { b->memory.gpuAddr(), uint32_t(size != 0 ? size : b->desc.size) };
        }

        void setTexture(uint32_t index, const RenderTexture *texture, RenderTextureLayout, const RenderTextureView *view) override
        {
            if (kind != Kind::Texture || index >= count || memory.block == nullptr)
                return;

            auto *slot = reinterpret_cast<DkImageDescriptor *>(memory.cpuAddr()) + index;
            if (texture == nullptr)
            {
                memset(slot, 0, sizeof(*slot));
            }
            else
            {
                DkImageView dkView = (view != nullptr) ? static_cast<const Deko3DTextureView *>(view)->view : static_cast<const Deko3DTexture *>(texture)->makeView();
                dkImageDescriptorInitialize(slot, &dkView, false, false);
            }

            dirty = true;
        }

        void setSampler(uint32_t index, const RenderSampler *sampler) override
        {
            if (kind != Kind::Sampler || index >= count || memory.block == nullptr)
                return;

            auto *slot = reinterpret_cast<DkSamplerDescriptor *>(memory.cpuAddr()) + index;
            if (sampler == nullptr)
                memset(slot, 0, sizeof(*slot));
            else
                dkSamplerDescriptorInitialize(slot, &static_cast<const Deko3DSampler *>(sampler)->sampler);

            dirty = true;
        }

        void setAccelerationStructure(uint32_t, const RenderAccelerationStructure *) override { }
    };

    struct Deko3DPipeline : RenderPipeline
    {
        bool compute = false;
        std::vector<const DkShader *> shaders;
        std::deque<DkShader> shaderCopies; // stable addresses for shaders[]
        std::vector<std::shared_ptr<Deko3DMemory>> shaderCode; // keeps the code alive after the shader objects go
        std::vector<std::string> shaderNames; // for the fault trace
        uint32_t stageMask = 0;
        DkPrimitive primitive = DkPrimitive_Triangles;
        DkRasterizerState rasterizer;
        DkMultisampleState multisample;
        DkColorState color;
        DkColorWriteState colorWrite;
        DkBlendState blends[RenderGraphicsPipelineDesc::MaxRenderTargets];
        uint32_t blendCount = 0;
        DkDepthStencilState depthStencil;
        uint8_t stencilReadMask = 0xFF, stencilWriteMask = 0xFF, stencilReference = 0;
        std::vector<DkVtxAttribState> attribs;
        std::vector<DkVtxBufferState> vertexBuffers;
        bool dynamicDepthBias = false;
        float depthBias = 0, depthBiasClamp = 0, slopeScaledDepthBias = 0;
        uint32_t specConstants = 0; // UBO 3

        void addShader(const RenderShader *shader)
        {
            auto *s = static_cast<const Deko3DShader *>(shader);
            if (s == nullptr)
                return;

            if (s->valid)
            {
                shaderCopies.push_back(s->shader);
                shaders.push_back(&shaderCopies.back());
                shaderCode.push_back(s->code);
                shaderNames.push_back(s->name);
                stageMask |= 1u << s->stage;
            }
            else
            {
                shaders.clear(); // one missing stage makes the whole program unusable
                shaderNames.clear();
                stageMask = ~0u;
            }
        }

        bool usable() const { return stageMask != ~0u && !shaders.empty(); }

        explicit Deko3DPipeline(const RenderComputePipelineDesc &desc) : compute(true)
        {
            addShader(desc.computeShader);
        }

        explicit Deko3DPipeline(const RenderGraphicsPipelineDesc &desc)
        {
            auto *vertexShader = static_cast<const Deko3DShader *>(desc.vertexShader);
            if (desc.pixelShader == nullptr && desc.geometryShader == nullptr && vertexShader != nullptr && vertexShader->depthOnly != nullptr)
                vertexShader = vertexShader->depthOnly.get();

            addShader(vertexShader);
            addShader(desc.geometryShader);
            addShader(desc.pixelShader);
            primitive = ToPrimitive(desc.primitiveTopology);
            for (uint32_t i = 0; i < desc.specConstantsCount; i++)
            {
                if (desc.specConstants[i].index == 0)
                    specConstants = desc.specConstants[i].value;
            }


            dkRasterizerStateDefaults(&rasterizer);
            rasterizer.cullMode = ToCullFace(desc.cullMode);
            rasterizer.frontFace = ToFrontFace(desc.frontFace);
            rasterizer.depthClampEnable = !desc.depthClipEnabled;
            bool bias = desc.dynamicDepthBiasEnabled || desc.depthBias != 0 || desc.slopeScaledDepthBias != 0.0f;
            rasterizer.depthBiasEnableMask = bias ? DkPolygonFlag_All : 0;
            dynamicDepthBias = desc.dynamicDepthBiasEnabled;
            depthBias = float(desc.depthBias);
            depthBiasClamp = desc.depthBiasClamp;
            slopeScaledDepthBias = desc.slopeScaledDepthBias;

            dkMultisampleStateDefaults(&multisample);
            multisample.mode = ToMsMode(desc.multisampling.sampleCount);
            multisample.rasterizerMode = multisample.mode;
            multisample.alphaToCoverageEnable = desc.alphaToCoverageEnabled;

            dkColorStateDefaults(&color);
            dkColorWriteStateDefaults(&colorWrite);
            colorWrite.masks = 0;
            blendCount = std::max(desc.renderTargetCount, 1u);
            for (uint32_t i = 0; i < blendCount; i++)
            {
                const RenderBlendDesc &b = desc.renderTargetBlend[i];
                dkBlendStateDefaults(&blends[i]);
                if (b.blendEnabled)
                {
                    color.blendEnableMask |= 1u << i;
                    blends[i].colorBlendOp = ToBlendOp(b.blendOp);
                    blends[i].srcColorBlendFactor = ToBlendFactor(b.srcBlend);
                    blends[i].dstColorBlendFactor = ToBlendFactor(b.dstBlend);
                    blends[i].alphaBlendOp = ToBlendOp(b.blendOpAlpha);
                    blends[i].srcAlphaBlendFactor = ToBlendFactor(b.srcBlendAlpha);
                    blends[i].dstAlphaBlendFactor = ToBlendFactor(b.dstBlendAlpha);
                }

                colorWrite.masks |= uint32_t(b.renderTargetWriteMask & 0xF) << (i * 4);
            }

            if (desc.logicOpEnabled)
                color.logicOp = ToLogicOp(desc.logicOp);

            dkDepthStencilStateDefaults(&depthStencil);
            depthStencil.depthTestEnable = desc.depthEnabled;
            depthStencil.depthWriteEnable = desc.depthWriteEnabled;
            depthStencil.depthCompareOp = ToCompareOp(desc.depthFunction);
            depthStencil.stencilTestEnable = desc.stencilEnabled;
            depthStencil.stencilFrontFailOp = ToStencilOp(desc.stencilFrontFace.failOp);
            depthStencil.stencilFrontPassOp = ToStencilOp(desc.stencilFrontFace.passOp);
            depthStencil.stencilFrontDepthFailOp = ToStencilOp(desc.stencilFrontFace.depthFailOp);
            depthStencil.stencilFrontCompareOp = ToCompareOp(desc.stencilFrontFace.compareFunction);
            depthStencil.stencilBackFailOp = ToStencilOp(desc.stencilBackFace.failOp);
            depthStencil.stencilBackPassOp = ToStencilOp(desc.stencilBackFace.passOp);
            depthStencil.stencilBackDepthFailOp = ToStencilOp(desc.stencilBackFace.depthFailOp);
            depthStencil.stencilBackCompareOp = ToCompareOp(desc.stencilBackFace.compareFunction);
            stencilReadMask = uint8_t(desc.stencilReadMask);
            stencilWriteMask = uint8_t(desc.stencilWriteMask);
            stencilReference = uint8_t(desc.stencilReference);


            uint32_t slotCount = 0;
            for (uint32_t i = 0; i < desc.inputSlotsCount; i++)
                slotCount = std::max(slotCount, desc.inputSlots[i].index + 1);

            vertexBuffers.resize(slotCount, DkVtxBufferState { 0, 0 });
            for (uint32_t i = 0; i < desc.inputSlotsCount; i++)
            {
                const RenderInputSlot &slot = desc.inputSlots[i];
                vertexBuffers[slot.index] = { slot.stride, slot.classification == RenderInputSlotClassification::PER_INSTANCE_DATA ? 1u : 0u };
            }

            for (uint32_t i = 0; i < desc.inputElementsCount; i++)
            {
                const RenderInputElement &e = desc.inputElements[i];
                // The converter compacts guest input locations (uam allows 16); follow the vertex shader's remap.
                uint32_t location = (e.location < MaxVertexInputs && vertexShader != nullptr) ? vertexShader->vertexInputRemap[e.location] : e.location;
                if (location == VertexInputUnused || location >= MaxVertexInputs)
                    continue;

                if (attribs.size() <= location)
                    attribs.resize(location + 1, DkVtxAttribState {});

                DkVtxAttribState &a = attribs[location];
                DkVtxAttribSize size;
                DkVtxAttribType type;
                bool bgra = false;
                if (!GetVertexFormat(e.format, size, type, bgra))
                    continue;

                a.bufferId = e.slotIndex;
                a.isFixed = 0;
                a.offset = e.alignedByteOffset;
                a.size = size;
                a.type = type;
                a.isBgra = bgra;
            }

            // Unused locations read a constant zero instead of a buffer.
            for (DkVtxAttribState &a : attribs)
            {
                if (a.size == 0)
                {
                    a.isFixed = 1;
                    a.size = DkVtxAttribSize_1x32;
                    a.type = DkVtxAttribType_Float;
                }
            }
        }

        std::string name; // guest shaders: "file:hash" (deko3d fault trace)
        void setName(const std::string &n) override { name = n; }
        RenderPipelineProgram getProgram(const std::string &) const override { return {}; }
    };

    struct Deko3DFramebuffer : RenderFramebuffer
    {
        std::vector<DkImageView> colors;
        DkImageView depth;
        bool hasDepth = false;
        uint32_t width = 0, height = 0;

        explicit Deko3DFramebuffer(const RenderFramebufferDesc &desc)
        {
            for (uint32_t i = 0; i < desc.colorAttachmentsCount; i++)
            {
                if (desc.colorAttachmentViews != nullptr && desc.colorAttachmentViews[i] != nullptr)
                    colors.push_back(static_cast<const Deko3DTextureView *>(desc.colorAttachmentViews[i])->view);
                else
                    colors.push_back(static_cast<const Deko3DTexture *>(desc.colorAttachments[i])->makeView());

                auto *t = static_cast<const Deko3DTexture *>(desc.colorAttachments[i]);
                width = t->desc.width;
                height = t->desc.height;
            }

            // The game's shadow cascades pass only the view of their array slice.
            if (desc.depthAttachmentView != nullptr)
            {
                auto *v = static_cast<const Deko3DTextureView *>(desc.depthAttachmentView);
                depth = v->view;
                hasDepth = true;
                width = v->width;
                height = v->height;
            }
            else if (desc.depthAttachment != nullptr)
            {
                auto *t = static_cast<const Deko3DTexture *>(desc.depthAttachment);
                depth = t->makeView();
                hasDepth = true;
                width = t->desc.width;
                height = t->desc.height;
            }
        }

        uint32_t getWidth() const override { return width; }
        uint32_t getHeight() const override { return height; }
    };

    struct Deko3DCommandFence : RenderCommandFence
    {
        DkFence fence {};
        bool signaled = false;
    };

    struct Deko3DCommandSemaphore : RenderCommandSemaphore
    {
        DkFence fence {};
        bool signaled = false;
    };

    struct Deko3DQueryPool : RenderQueryPool
    {
        std::vector<uint64_t> results;
        explicit Deko3DQueryPool(uint32_t count) : results(count, 0) { }
        void queryResults() override { }
        const uint64_t *getResults() const override { return results.data(); }
        uint32_t getCount() const override { return uint32_t(results.size()); }
    };

    // Command list.

    struct Deko3DCommandList;
    static std::mutex g_commandListsMutex;
    static std::vector<Deko3DCommandList *> g_commandLists;

    struct Deko3DCommandList : RenderCommandList
    {
        static constexpr uint32_t ChunkSize = 256 * 1024;

        DkDevice device;
        DkCmdBuf cmdbuf = nullptr;
        DkCmdList list = 0;
        std::vector<Deko3DMemory> chunks;
        size_t usedChunks = 0;

        const Deko3DPipeline *pipeline = nullptr;
        const Deko3DFramebuffer *framebuffer = nullptr;
        std::vector<DkScissor> scissors;
        bool warnedNoShaders = false;

        // shortcut: debug aid while the GPU faults on hardware; the last commands recorded, dumped when a submit
        // leaves the queue in the error state. Remove with ValidateSubmits once rendering is stable.
        static constexpr uint32_t TraceSize = 128;
        char traceLines[TraceSize][160];
        DkFence traceFences[TraceSize];
        uint32_t traceCount = 0;

        void trace(const char *format, ...)
        {
            if (!ValidateSubmits)
                return;

            // A fence after the previous command: on a fault, the signalled ones show how far the GPU got.
            if (traceCount != 0)
                dkCmdBufSignalFence(cmdbuf, &traceFences[(traceCount - 1) % TraceSize], false);

            va_list args;
            va_start(args, format);
            vsnprintf(traceLines[traceCount % TraceSize], sizeof(traceLines[0]), format, args);
            va_end(args);
            traceFences[traceCount % TraceSize] = DkFence{};
            traceCount++;
        }

        void traceDraw(const char *name, uint32_t count, uint32_t instances)
        {
            auto shaderName = [&](size_t i) { return pipeline && i < pipeline->shaderNames.size() && !pipeline->shaderNames[i].empty() ? pipeline->shaderNames[i].c_str() : "engine"; };
            trace("%s %u x%u fb %ux%u usable %d vs %s ps %s", name, count, instances, framebuffer ? framebuffer->width : 0,
                framebuffer ? framebuffer->height : 0, pipeline ? int(pipeline->usable()) : -1, shaderName(0), shaderName(1));
        }

        // GPU profile: a timestamp after every draw, clear and copy of one frame, summed up per pixel shader and
        // target size once the list is recorded again (its fence has been waited for by then).
        static constexpr uint32_t MaxProfileMarks = 8192;
        Deko3DMemory profileMemory;
        std::vector<std::string> profileLabels;
        std::vector<std::array<uint32_t, 5>> profileTextures; // per mark: texture slots 0-3 and sampler 0 (breadcrumbs)
        const uint8_t *sharedConstantsCpu = nullptr;
        bool profiling = false;
        uint32_t drawCount = 0;

        void profileMark(const char *what)
        {
            if (!profiling || profileLabels.size() >= MaxProfileMarks)
                return;

            const char *shader = what;
            if (shader == nullptr)
                shader = pipeline && !pipeline->shaderNames.empty() && !pipeline->shaderNames.back().empty() ? pipeline->shaderNames.back().c_str() : pipeline && pipeline->depthStencil.depthWriteEnable ? "engine shader, depth" : "engine shader";

            char label[256];
            snprintf(label, sizeof(label), "%4ux%-4u %s", framebuffer ? framebuffer->width : 0, framebuffer ? framebuffer->height : 0, shader);
            // Breadcrumbs only: the vertex shader and the texture/sampler slots 0-3 (SharedConstants) too; the printed
            // profile groups by the label, so not there.
            uint32_t tex[4] = {}, smp = 0;
            if (!printProfile && what == nullptr && sharedConstantsCpu != nullptr)
            {
                memcpy(tex, sharedConstantsCpu, sizeof(tex));
                memcpy(&smp, sharedConstantsCpu + 192, sizeof(smp));
                snprintf(label + strlen(label), sizeof(label) - strlen(label), " tex %u %u %u %u smp %u", tex[0], tex[1], tex[2], tex[3], smp);
            }
            if (!printProfile && what == nullptr && pipeline && pipeline->shaderNames.size() > 1)
                snprintf(label + strlen(label), sizeof(label) - strlen(label), " vs %s", pipeline->shaderNames.front().c_str());
            if (printProfile && framebuffer != nullptr) // which targets, for the list of passes
            {
                tex[0] = framebuffer->colors.empty() ? 0 : uint32_t(dkImageGetGpuAddr(framebuffer->colors[0].pImage) >> 8);
                tex[1] = framebuffer->hasDepth ? uint32_t(dkImageGetGpuAddr(framebuffer->depth.pImage) >> 8) : 0;
            }
            profileTextures.push_back({ tex[0], tex[1], tex[2], tex[3], smp });
            dkCmdBufReportCounter(cmdbuf, DkCounter_Timestamp, profileMemory.gpuAddr() + profileLabels.size() * 16);
            profileLabels.push_back(label);
        }

        bool printProfile = false;

        // shortcut: the marks are always on (breadcrumbs for the Wave Ocean GPU fault, see ReportGpuProgress); only the
        // requested frame is printed. Remove the always-on part once the fault is explained.
        void reportProgress() const
        {
            if (!profiling || profileLabels.empty())
                return;
            auto *marks = reinterpret_cast<const volatile uint64_t *>(profileMemory.cpuAddr());
            size_t done = 0;
            for (size_t i = 0; i < profileLabels.size(); i++)
                if (marks[i * 2 + 1] != 0)
                    done = i + 1;
            fprintf(stderr, "  command list %p: %zu of %zu marks done (%u draws), ssbo 0x%llX + 0x%X\n", (const void *)this, done, profileLabels.size(), drawCount, (unsigned long long)boundSsbo.addr, boundSsbo.size);
            if (done == profileLabels.size())
                return;
            for (size_t i = done > 3 ? done - 3 : 0; i < std::min(profileLabels.size(), done + 8); i++)
                fprintf(stderr, "    %s #%zu after %s\n", i < done ? "done   " : "PENDING", i, profileLabels[i].c_str());

            // The descriptors the first pending draws sample (as they are now).
            auto dump = [](const Deko3DDescriptorSet *set, const char *kind, uint32_t index)
            {
                if (set == nullptr || set->memory.block == nullptr || index >= set->count)
                {
                    fprintf(stderr, "      %s %u: outside the bound set (count %u)\n", kind, index, set ? set->count : 0);
                    return;
                }
                const uint32_t *w = reinterpret_cast<const uint32_t *>(set->memory.cpuAddr() + index * 32);
                fprintf(stderr, "      %s %u: %08X %08X %08X %08X %08X %08X %08X %08X\n", kind, index, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
            };
            for (size_t i = done; i < std::min(profileTextures.size(), done + 3); i++)
            {
                fprintf(stderr, "    #%zu descriptors:\n", i);
                for (int t = 0; t < 4; t++)
                    dump(boundSets[0], "image", profileTextures[i][t]);
                dump(boundSets[1], "sampler", profileTextures[i][4]);
            }
        }

        void profileBegin()
        {
            if (printProfile)
            {
                printProfile = false;
                auto *marks = reinterpret_cast<const volatile uint64_t *>(profileMemory.cpuAddr());
                std::map<std::string, std::pair<uint64_t, uint32_t>> sums;
                for (size_t i = 1; i < profileLabels.size(); i++)
                {
                    auto &sum = sums[profileLabels[i]];
                    sum.first += dkTimestampToNs(marks[i * 2 + 1] - marks[i * 2 - 1]);
                    sum.second++;
                }

                std::vector<std::pair<std::string, std::pair<uint64_t, uint32_t>>> sorted(sums.begin(), sums.end());
                std::sort(sorted.begin(), sorted.end(), [](auto &a, auto &b) { return a.second.first > b.second.first; });
                fprintf(stderr, "gpu frame: %.2f ms, %zu marks; ms / count / target / pixel shader\n",
                    dkTimestampToNs(marks[(profileLabels.size() - 1) * 2 + 1] - marks[1]) / 1e6, profileLabels.size());
                for (size_t i = 0; i < std::min<size_t>(sorted.size(), 40); i++)
                    fprintf(stderr, "gpu %7.2f %4u %s\n", sorted[i].second.first / 1e6, sorted[i].second.second, sorted[i].first.c_str());

                // The same draws in order, neighbours with one label together: the passes of the frame.
                for (size_t i = 1, first = 1; i < profileLabels.size(); i++)
                {
                    if (i + 1 < profileLabels.size() && profileLabels[i + 1] == profileLabels[first] && profileTextures[i + 1] == profileTextures[first])
                        continue;
                    fprintf(stderr, "pass %6.3f %4zu %08X %08X %s\n", dkTimestampToNs(marks[i * 2 + 1] - marks[first * 2 - 1]) / 1e6, i + 1 - first,
                        profileTextures[i][0], profileTextures[i][1], profileLabels[i].c_str());
                    first = i + 1;
                }
            }

            // Only the frame's main list: the copy lists hold no draws.
            if (drawCount > 20 && g_gpuProfileRequest.exchange(false))
                printProfile = true;

            // Breadcrumbs for a GPU fault cost the render thread a snprintf per draw: on only while BreadcrumbsAlways.
            static constexpr bool BreadcrumbsAlways = false;
            if ((printProfile || BreadcrumbsAlways) && profileMemory.block == nullptr)
                profileMemory.allocate(device, MaxProfileMarks * 16, 0x100, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuUncached);
            profiling = (printProfile || BreadcrumbsAlways) && profileMemory.block != nullptr;
            if (profiling) // the previous run of this list is finished: its marks can be cleared
                memset(profileMemory.cpuAddr(), 0, profileLabels.size() * 16);
            profileLabels.clear();
            profileTextures.clear();
            drawCount = 0;
        }

        void dumpTrace() const
        {
            uint32_t first = traceCount > TraceSize ? traceCount - TraceSize : 0;
            fprintf(stderr, "  command list %p: %u commands recorded, last %u (done = GPU finished it):\n", (const void *)this, traceCount, traceCount - first);
            for (uint32_t i = first; i < traceCount; i++)
            {
                DkFence fence = traceFences[i % TraceSize];
                bool done = dkFenceWait(&fence, 0) == DkResult_Success;
                fprintf(stderr, "    #%u %s %s\n", i, done ? "done   " : "PENDING", traceLines[i % TraceSize]);
            }
        }

        // UBO 4 (push constants) at +0 and UBO 3 (spec constants) at +PushConstantsSize, both updated in-stream
        // with dkCmdBufPushConstants so each draw sees the values recorded before it.
        static constexpr uint32_t PushConstantsSize = 0x100;
        static constexpr uint32_t SpecConstantsSize = 0x100;
        static constexpr uint32_t TimesSize = 32; // GPU timestamps of the first and the last command, after the constants
        Deko3DMemory constants;
        const Deko3DPipelineLayout *graphicsLayout = nullptr;
        const Deko3DPipelineLayout *computeLayout = nullptr;

        static void AddMemory(void *userData, DkCmdBuf, size_t minReqSize)
        {
            static_cast<Deko3DCommandList *>(userData)->addChunk(minReqSize);
        }

        explicit Deko3DCommandList(DkDevice device) : device(device)
        {
            DkCmdBufMaker maker;
            dkCmdBufMakerDefaults(&maker, device);
            maker.userData = this;
            maker.cbAddMem = AddMemory;
            cmdbuf = dkCmdBufCreate(&maker);
            constants.allocate(device, PushConstantsSize + SpecConstantsSize + TimesSize, DK_UNIFORM_BUF_ALIGNMENT, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_ZeroFillInit);
            std::lock_guard lock(g_commandListsMutex);
            g_commandLists.push_back(this);
        }

        ~Deko3DCommandList() override
        {
            {
                std::lock_guard lock(g_commandListsMutex);
                std::erase(g_commandLists, this);
            }
            dkCmdBufDestroy(cmdbuf);
            constants.release();
            profileMemory.release();
            for (auto &chunk : chunks)
                chunk.release();
        }

        void addChunk(size_t minSize)
        {
            // Reuse chunks from earlier recordings; the caller fences before re-recording a list.
            if (usedChunks == chunks.size() || dkMemBlockGetSize(chunks[usedChunks].block) < minSize)
            {
                Deko3DMemory chunk;
                if (!chunk.allocate(device, std::max<size_t>(ChunkSize, minSize), DK_CMDMEM_ALIGNMENT, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached))
                {
                    fprintf(stderr, "deko3d: out of command memory\n");
                    return;
                }

                chunks.insert(chunks.begin() + usedChunks, chunk);
            }

            Deko3DMemory &chunk = chunks[usedChunks++];
            dkCmdBufAddMemory(cmdbuf, chunk.block, chunk.offset, dkMemBlockGetSize(chunk.block) - chunk.offset);
        }

        void begin() override
        {
            dkCmdBufClear(cmdbuf);
            traceCount = 0;
            boundSets[0] = boundSets[1] = nullptr;
            sharedConstantsCpu = nullptr;
            usedChunks = 0;
            addChunk(ChunkSize);
            // The GPU L2 isn't coherent with CPU writes: upload buffers the CPU refilled since the last submit could
            // be read stale (random text glyphs went missing). Vulkan makes host writes visible at submit; do the same.
            // Constants too (shader cache): the barriers between passes may leave them out.
            dkCmdBufBarrier(cmdbuf, DkBarrier_None, DkInvalidateFlags_L2Cache | DkInvalidateFlags_Image | DkInvalidateFlags_Shader | DkInvalidateFlags_Descriptors);

            clipMask = ~0u;
            diagDraw = 0;
            pipeline = nullptr;
            framebuffer = nullptr;
            scissors.clear();
            graphicsLayout = computeLayout = nullptr;
            // The previous run of this list is finished (its fence has been waited for).
            if (drawCount > 20) // the frame's main list: the copy lists hold no draws
            {
                auto *times = reinterpret_cast<const volatile uint64_t *>(constants.cpuAddr() + PushConstantsSize + SpecConstantsSize);
                const uint64_t ns = dkTimestampToNs(times[3] - times[1]);
                if (times[3] > times[1] && ns < 1000000000)
                {
                    g_gpuFrameNs += ns;
                    g_gpuFrames++;
                    if (ns > g_gpuSlowestFrameNs)
                        g_gpuSlowestFrameNs = ns;
                }
            }

            copied = true;
            // Off: on, frames took 0.4-0.7 ms longer with 64, 128 and 256 pixel tiles (run61).
            dkCmdBufTiledCacheOp(cmdbuf, g_diagVariant == 28 ? DkTiledCacheOp_Enable : DkTiledCacheOp_Disable);
            dkCmdBufReportCounter(cmdbuf, DkCounter_Timestamp, constants.gpuAddr() + PushConstantsSize + SpecConstantsSize);
            profileBegin();
            profileMark("begin");

            DkBufExtents push { constants.gpuAddr(), PushConstantsSize };
            DkBufExtents spec { constants.gpuAddr() + PushConstantsSize, SpecConstantsSize };
            for (DkStage stage : { DkStage_Vertex, DkStage_Fragment, DkStage_Compute })
            {
                dkCmdBufBindUniformBuffers(cmdbuf, stage, UboPushConstants, &push, 1);
                dkCmdBufBindUniformBuffers(cmdbuf, stage, UboSpecConstants, &spec, 1);
            }
        }

        void pushConstants(const Deko3DPipelineLayout *layout, uint32_t rangeIndex, const void *data, uint32_t offset, uint32_t size)
        {
            if (layout == nullptr || rangeIndex >= layout->pushConstantRanges.size())
                return;

            const RenderPushConstantRange &range = layout->pushConstantRanges[rangeIndex];
            if (size == 0)
                size = range.size;

            uint32_t start = range.offset + offset;
            if (start + size > PushConstantsSize)
                return;

            dkCmdBufPushConstants(cmdbuf, constants.gpuAddr(), PushConstantsSize, start, size, data);
        }

        // Image and sampler sets bound in this list. The game creates textures mid-frame (level streaming) into slots
        // of destroyed ones; without a fresh invalidate the GPU keeps the cached header and reads freed memory.
        const Deko3DDescriptorSet *boundSets[2] = {};
        DkBufExtents boundSsbo {};

        void refreshDescriptors()
        {
            for (const Deko3DDescriptorSet *set : boundSets)
            {
                if (set != nullptr && set->dirty)
                {
                    dkCmdBufBarrier(cmdbuf, DkBarrier_None, DkInvalidateFlags_Descriptors);
                    for (const Deko3DDescriptorSet *s : boundSets)
                        if (s != nullptr)
                            s->dirty = false;
                    return;
                }
            }
        }

        void bindDescriptorSet(RenderDescriptorSet *renderSet)
        {
            auto *set = static_cast<Deko3DDescriptorSet *>(renderSet);
            if (set == nullptr)
                return;

            if (set->dirty && set->kind != Deko3DDescriptorSet::Kind::Buffer)
            {
                // CPU-written descriptors: drop the GPU's cached copies before the next use.
                dkCmdBufBarrier(cmdbuf, DkBarrier_None, DkInvalidateFlags_Descriptors);
                set->dirty = false;
            }

            if (set->kind != Deko3DDescriptorSet::Kind::Buffer)
                boundSets[set->kind == Deko3DDescriptorSet::Kind::Texture ? 0 : 1] = set;

            trace("  descriptors kind %d count %u addr 0x%llx", int(set->kind), set->count, (unsigned long long)(set->kind == Deko3DDescriptorSet::Kind::Buffer ? set->buffer.addr : (set->memory.block ? set->memory.gpuAddr() : 0)));
            switch (set->kind)
            {
            case Deko3DDescriptorSet::Kind::Texture:
                dkCmdBufBindImageDescriptorSet(cmdbuf, set->memory.gpuAddr(), set->count);
                break;
            case Deko3DDescriptorSet::Kind::Sampler:
                dkCmdBufBindSamplerDescriptorSet(cmdbuf, set->memory.gpuAddr(), set->count);
                break;
            case Deko3DDescriptorSet::Kind::Buffer:
                if (set->buffer.addr != 0)
                {
                    for (DkStage stage : { DkStage_Vertex, DkStage_Fragment, DkStage_Compute })
                        dkCmdBufBindStorageBuffers(cmdbuf, stage, SsboReadWrite, &set->buffer, 1);
                    boundSsbo = set->buffer;
                }
                break;
            }
        }

        void end() override
        {
            if (ValidateSubmits && traceCount != 0) // the fence after the last command (see trace)
                dkCmdBufSignalFence(cmdbuf, &traceFences[(traceCount - 1) % TraceSize], false);
            dkCmdBufBarrier(cmdbuf, DkBarrier_Full, 0); // the time stamp after all the draws
            dkCmdBufReportCounter(cmdbuf, DkCounter_Timestamp, constants.gpuAddr() + PushConstantsSize + SpecConstantsSize + 16);
            list = dkCmdBufFinishList(cmdbuf);
        }

        void barriers(RenderBarrierStages, const RenderBufferBarrier *, uint32_t, const RenderTextureBarrier *, uint32_t) override
        {
            // Passes that read what was just drawn only wait for its pixels: 0.2 ms a frame faster than the full barrier
            // (run62). Copies and compute jobs need the full one.
            if (std::exchange(copied, false))
                dkCmdBufBarrier(cmdbuf, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Shader | DkInvalidateFlags_Descriptors | DkInvalidateFlags_L2Cache);
            else
                dkCmdBufBarrier(cmdbuf, DkBarrier_Fragments, DkInvalidateFlags_Image);
        }

        bool canDraw()
        {
            if (pipeline != nullptr && pipeline->usable())
                return true;

            if (!warnedNoShaders)
            {
                fprintf(stderr, "deko3d: skipping draws, pipeline has no DKSH shaders yet\n");
                warnedNoShaders = true;
            }

            return false;
        }

        void dispatch(uint32_t x, uint32_t y, uint32_t z) override
        {
            copied = true;
            trace("%s", __func__);
            if (canDraw())
            {
                refreshDescriptors();
                dkCmdBufDispatchCompute(cmdbuf, x, y, z);
            }
        }

        void traceRays(uint32_t, uint32_t, uint32_t, RenderBufferReference, const RenderShaderBindingGroupsInfo &) override { }

        // deko3d turns on all 8 clip distances once, at queue creation. The GPU tests them per block of pixels, and on
        // small or steep triangles that drops visible pixels even when the distances are positive (holes in hair, white
        // specks on clothes). Enable only what the game uses: register ClipDistanceEnable, 0x544, one bit per distance.
        bool copied = true; // copies or compute jobs since the last barrier (or a new list)
        uint32_t clipMask = ~0u;
        uint32_t diagDraw = 0;
        float dynamicBias[3]{};
        // Returns false to skip the draw. undoDiag() puts the pipeline's own state back.
        bool applyDiag()
        {
            diagDraw++;
            const uint32_t variant = g_diagVariant;
            if (variant == 0 || pipeline->shaderNames.empty() || pipeline->shaderNames.back().find("CharacterMaterial") == std::string::npos)
                return true;

            const bool blended = pipeline->color.blendEnableMask != 0;
            if (variant < 20)
            {
                const uint32_t spec = pipeline->specConstants | (diagDraw & 0xFFFF) << 8 | variant << 24;
                dkCmdBufPushConstants(cmdbuf, constants.gpuAddr() + PushConstantsSize, SpecConstantsSize, 0, sizeof(uint32_t), &spec);
            }
            else if (variant == 20 && blended) // layers on top ignore depth
            {
                DkDepthStencilState state = pipeline->depthStencil;
                state.depthCompareOp = DkCompareOp_Always;
                dkCmdBufBindDepthStencilState(cmdbuf, &state);
            }
            else if (variant == 21)
            {
                dkCmdBufBarrier(cmdbuf, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Shader | DkInvalidateFlags_Descriptors | DkInvalidateFlags_L2Cache);
            }
            else if (variant == 22 || variant == 23)
            {
                DkRasterizerState state = pipeline->rasterizer;
                if (variant == 22)
                    state.depthBiasEnableMask = 0;
                else
                    state.cullMode = DkFace_None;
                dkCmdBufBindRasterizerState(cmdbuf, &state);
            }
            else if (variant == 25 && blended) // only the fragment order
            {
                dkCmdBufBarrier(cmdbuf, DkBarrier_Fragments, 0);
            }
            else if (variant == 26)
            {
                DkRasterizerState state = pipeline->rasterizer;
                state.depthClampEnable = true;
                dkCmdBufBindRasterizerState(cmdbuf, &state);
            }
            else if (variant == 27 && blended) // layers on top a little nearer (reverse Z)
            {
                dkCmdBufSetDepthBias(cmdbuf, 2048.0f, 0.0f, 0.0f);
            }
            return variant != 24 || !blended;
        }

        void undoDiag()
        {
            const uint32_t variant = g_diagVariant;
            if (variant == 0)
                return;

            dkCmdBufPushConstants(cmdbuf, constants.gpuAddr() + PushConstantsSize, SpecConstantsSize, 0, sizeof(uint32_t), &pipeline->specConstants);
            dkCmdBufBindDepthStencilState(cmdbuf, &pipeline->depthStencil);
            dkCmdBufBindRasterizerState(cmdbuf, &pipeline->rasterizer);
            dkCmdBufSetDepthBias(cmdbuf, dynamicBias[0], dynamicBias[1], dynamicBias[2]);
        }

        void updateClipMask()
        {
            const uint32_t mask = g_switchClipPlaneEnabled && pipeline->dynamicDepthBias; // dynamic bias: game pipelines only
            if (mask == clipMask)
                return;

            clipMask = mask;
            const uint32_t command = 0x80000544u | mask << 16;
            dkCmdBufReplayCmds(cmdbuf, &command, 1);
        }

        void drawInstanced(uint32_t vertexCount, uint32_t instanceCount, uint32_t startVertex, uint32_t startInstance) override
        {
            traceDraw(__func__, vertexCount, instanceCount);
            if (canDraw())
            {
                refreshDescriptors();
                updateClipMask();
                dkCmdBufDraw(cmdbuf, pipeline->primitive, vertexCount, instanceCount, startVertex, startInstance);
            }
            drawCount++;
            profileMark(nullptr);
        }

        void drawIndexedInstanced(uint32_t indexCount, uint32_t instanceCount, uint32_t startIndex, int32_t baseVertex, uint32_t startInstance) override
        {
            traceDraw(__func__, indexCount, instanceCount);
            if (canDraw())
            {
                refreshDescriptors();
                updateClipMask();
                if (applyDiag())
                    dkCmdBufDrawIndexed(cmdbuf, pipeline->primitive, indexCount, instanceCount, startIndex, baseVertex, startInstance);
                undoDiag();
            }
            drawCount++;
            profileMark(nullptr);
        }

        void setPipeline(const RenderPipeline *renderPipeline) override
        {
            pipeline = static_cast<const Deko3DPipeline *>(renderPipeline);
            if (pipeline == nullptr || !pipeline->usable())
                return;

            trace("  pipeline %zu shaders, %zu attribs, %zu vertex buffers", pipeline->shaders.size(), pipeline->attribs.size(), pipeline->vertexBuffers.size());
            dkCmdBufBindShaders(cmdbuf, pipeline->compute ? DkStageFlag_Compute : DkStageFlag_GraphicsMask, pipeline->shaders.data(), uint32_t(pipeline->shaders.size()));
            dkCmdBufPushConstants(cmdbuf, constants.gpuAddr() + PushConstantsSize, SpecConstantsSize, 0, sizeof(uint32_t), &pipeline->specConstants);
            if (pipeline->compute)
                return;

            dkCmdBufBindRasterizerState(cmdbuf, &pipeline->rasterizer);
            dkCmdBufBindMultisampleState(cmdbuf, &pipeline->multisample);
            dkCmdBufBindColorState(cmdbuf, &pipeline->color);
            dkCmdBufBindColorWriteState(cmdbuf, &pipeline->colorWrite);
            dkCmdBufBindBlendStates(cmdbuf, 0, pipeline->blends, pipeline->blendCount);
            dkCmdBufBindDepthStencilState(cmdbuf, &pipeline->depthStencil);
            dkCmdBufSetStencil(cmdbuf, DkFace_FrontAndBack, pipeline->stencilWriteMask, pipeline->stencilReference, pipeline->stencilReadMask);
            dkCmdBufBindVtxAttribState(cmdbuf, pipeline->attribs.data(), uint32_t(pipeline->attribs.size()));
            dkCmdBufBindVtxBufferState(cmdbuf, pipeline->vertexBuffers.data(), uint32_t(pipeline->vertexBuffers.size()));
            applyPrimitiveRestart();
            if (!pipeline->dynamicDepthBias)
                dkCmdBufSetDepthBias(cmdbuf, pipeline->depthBias, pipeline->depthBiasClamp, pipeline->slopeScaledDepthBias);
        }

        void setComputePipelineLayout(const RenderPipelineLayout *layout) override { computeLayout = static_cast<const Deko3DPipelineLayout *>(layout); }
        void setComputePushConstants(uint32_t rangeIndex, const void *data, uint32_t offset, uint32_t size) override { pushConstants(computeLayout, rangeIndex, data, offset, size); }
        void setComputeDescriptorSet(RenderDescriptorSet *set, uint32_t) override { bindDescriptorSet(set); }
        void setGraphicsPipelineLayout(const RenderPipelineLayout *layout) override { graphicsLayout = static_cast<const Deko3DPipelineLayout *>(layout); }
        void setGraphicsPushConstants(uint32_t rangeIndex, const void *data, uint32_t offset, uint32_t size) override { pushConstants(graphicsLayout, rangeIndex, data, offset, size); }
        // Sets are identified by kind, not index: the game's heaps (sets 0-2 share one texture set) and the
        // engine's own layouts all map to the single image/sampler descriptor set bindings deko3d has.
        void setGraphicsDescriptorSet(RenderDescriptorSet *set, uint32_t) override { bindDescriptorSet(set); }
        // Root CBVs map onto uniform buffer slots bound by GPU address (the game's D3D12 constant model).
        void setGraphicsRootDescriptor(RenderBufferReference ref, uint32_t index) override
        {
            auto *buffer = static_cast<const Deko3DBuffer *>(ref.ref);
            if (buffer == nullptr || ref.offset >= buffer->desc.size)
                return;

            DkBufExtents extents { ToGpuAddr(ref), uint32_t(std::min<uint64_t>(buffer->desc.size - ref.offset, 0x10000)) };
            trace("  ubo %u addr 0x%llx size 0x%x", index, (unsigned long long)extents.addr, extents.size);
            if (index == 2 && buffer->memory.block != nullptr && dkMemBlockGetCpuAddr(buffer->memory.block) != nullptr && buffer->desc.size - ref.offset >= 196)
                sharedConstantsCpu = buffer->memory.cpuAddr() + ref.offset;
            dkCmdBufBindUniformBuffers(cmdbuf, DkStage_Vertex, index, &extents, 1);
            dkCmdBufBindUniformBuffers(cmdbuf, DkStage_Fragment, index, &extents, 1);
        }
        void setRaytracingPipelineLayout(const RenderPipelineLayout *) override { }
        void setRaytracingPushConstants(uint32_t, const void *, uint32_t, uint32_t) override { }
        void setRaytracingDescriptorSet(RenderDescriptorSet *, uint32_t) override { }

        // Like plume's Vulkan backend: strips restart at the all-ones index of the bound format (deko3d defaults to
        // off); lists never do, since 0xFFFF can be a real vertex there.
        uint32_t restartIndex = 0xFFFF;
        void applyPrimitiveRestart()
        {
            bool strip = pipeline != nullptr && (pipeline->primitive == DkPrimitive_TriangleStrip || pipeline->primitive == DkPrimitive_LineStrip);
            dkCmdBufSetPrimitiveRestart(cmdbuf, strip, restartIndex);
        }

        void setIndexBuffer(const RenderIndexBufferView *view) override
        {
            if (view != nullptr && view->buffer.ref != nullptr)
            {
                trace("  index buffer 0x%llx", (unsigned long long)ToGpuAddr(view->buffer));
                DkIdxFormat format = ToIndexFormat(view->format);
                dkCmdBufBindIdxBuffer(cmdbuf, format, ToGpuAddr(view->buffer));
                restartIndex = format == DkIdxFormat_Uint32 ? 0xFFFFFFFFu : format == DkIdxFormat_Uint8 ? 0xFFu : 0xFFFFu;
                applyPrimitiveRestart();
            }
        }

        void setVertexBuffers(uint32_t startSlot, const RenderVertexBufferView *views, uint32_t viewCount, const RenderInputSlot *) override
        {
            // Unbound slots get a zeroed buffer instead of address 0: the vertex fetch unit can still read enabled
            // streams, and address 0 is an MMU fault (Vulkan covers this with null descriptors).
            static Deko3DMemory s_nullVertexBuffer;
            static constexpr uint32_t NullVertexBufferSize = 0x10000;
            if (s_nullVertexBuffer.block == nullptr)
                s_nullVertexBuffer.allocate(device, NullVertexBufferSize, 0x100, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_ZeroFillInit);

            std::vector<DkBufExtents> extents(viewCount);
            for (uint32_t i = 0; i < viewCount; i++)
            {
                extents[i] = { ToGpuAddr(views[i].buffer), views[i].size };
                if (extents[i].addr == 0 || extents[i].size == 0)
                    extents[i] = { s_nullVertexBuffer.gpuAddr(), NullVertexBufferSize };
            }

            for (uint32_t i = 0; i < viewCount; i++)
                trace("  vertex buffer %u addr 0x%llx size 0x%x", startSlot + i, (unsigned long long)extents[i].addr, extents[i].size);
            dkCmdBufBindVtxBuffers(cmdbuf, startSlot, extents.data(), viewCount);
        }

        void setViewports(const RenderViewport *viewports, uint32_t count) override
        {
            std::vector<DkViewport> dk(count);
            for (uint32_t i = 0; i < count; i++)
                dk[i] = { viewports[i].x, viewports[i].y, viewports[i].width, viewports[i].height, viewports[i].minDepth, viewports[i].maxDepth };

            dkCmdBufSetViewports(cmdbuf, 0, dk.data(), count);
        }

        static DkScissor ToScissor(const RenderRect &r)
        {
            return { uint32_t(std::max(r.left, 0)), uint32_t(std::max(r.top, 0)), uint32_t(std::max(r.right - r.left, 0)), uint32_t(std::max(r.bottom - r.top, 0)) };
        }

        void setScissors(const RenderRect *rects, uint32_t count) override
        {
            scissors.resize(count);
            for (uint32_t i = 0; i < count; i++)
                scissors[i] = ToScissor(rects[i]);

            dkCmdBufSetScissors(cmdbuf, 0, scissors.data(), count);
        }

        void setFramebuffer(const RenderFramebuffer *renderFramebuffer) override
        {
            trace("%s", __func__);
            framebuffer = static_cast<const Deko3DFramebuffer *>(renderFramebuffer);
            if (framebuffer == nullptr)
            {
                dkCmdBufBindRenderTargets(cmdbuf, nullptr, 0, nullptr);
                return;
            }

            std::vector<const DkImageView *> colors;
            for (const DkImageView &view : framebuffer->colors)
                colors.push_back(&view);

            dkCmdBufBindRenderTargets(cmdbuf, colors.data(), uint32_t(colors.size()), framebuffer->hasDepth ? &framebuffer->depth : nullptr);
        }

        void setDepthBias(float depthBias, float depthBiasClamp, float slopeScaledDepthBias) override
        {
            dynamicBias[0] = depthBias;
            dynamicBias[1] = depthBiasClamp;
            dynamicBias[2] = slopeScaledDepthBias;
            dkCmdBufSetDepthBias(cmdbuf, depthBias, depthBiasClamp, slopeScaledDepthBias);
        }

        // Runs `clear` once per rect with the scissor narrowed to it, then restores the scissors.
        template <typename F>
        void withClearRects(const RenderRect *rects, uint32_t count, F clear)
        {
            if (count == 0)
            {
                DkScissor full { 0, 0, framebuffer ? framebuffer->width : 0x4000, framebuffer ? framebuffer->height : 0x4000 };
                dkCmdBufSetScissors(cmdbuf, 0, &full, 1);
                clear();
            }

            for (uint32_t i = 0; i < count; i++)
            {
                DkScissor s = ToScissor(rects[i]);
                dkCmdBufSetScissors(cmdbuf, 0, &s, 1);
                clear();
            }

            if (!scissors.empty())
                dkCmdBufSetScissors(cmdbuf, 0, scissors.data(), uint32_t(scissors.size()));
        }

        void clearColor(uint32_t attachmentIndex, RenderColor color, const RenderRect *rects, uint32_t count) override
        {
            trace("%s", __func__);
            withClearRects(rects, count, [&] { dkCmdBufClearColor(cmdbuf, attachmentIndex, DkColorMask_RGBA, color.rgba); });
            profileMark("clear color");
        }

        void clearDepthStencil(bool clearDepth, bool clearStencil, float depthValue, uint32_t stencilValue, const RenderRect *rects, uint32_t count) override
        {
            trace("%s", __func__);
            withClearRects(rects, count, [&] { dkCmdBufClearDepthStencil(cmdbuf, clearDepth, depthValue, clearStencil ? 0xFF : 0, uint8_t(stencilValue)); });
            profileMark("clear depth");
        }

        void copyBufferRegion(RenderBufferReference dst, RenderBufferReference src, uint64_t size) override
        {
            copied = true;
            trace("%s", __func__);
            dkCmdBufCopyBuffer(cmdbuf, ToGpuAddr(src), ToGpuAddr(dst), uint32_t(size));
        }

        static DkImageView SubresourceView(const RenderTextureCopyLocation &loc)
        {
            auto *t = static_cast<const Deko3DTexture *>(loc.texture);
            DkImageView view = t->makeView(loc.subresource.mipLevel, 1, loc.subresource.arrayIndex, 1);
            if (t->type == DkImageType_2DArray || t->type == DkImageType_Cubemap || t->type == DkImageType_CubemapArray)
                view.type = DkImageType_2D;

            return view;
        }

        static uint32_t MipExtent(uint32_t size, uint32_t mip) { return std::max(size >> mip, 1u); }

        void copyTextureRegion(const RenderTextureCopyLocation &dst, const RenderTextureCopyLocation &src, uint32_t dstX, uint32_t dstY, uint32_t dstZ, const RenderBox *srcBox) override
        {
            copied = true;
            trace("%s", __func__);
            if (dst.type == RenderTextureCopyType::SUBRESOURCE && src.type == RenderTextureCopyType::PLACED_FOOTPRINT)
            {
                const auto &fp = src.placedFootprint;
                FormatInfo info = GetFormatInfo(fp.format);
                trace("  footprint fmt %d %ux%ux%u rowWidth %u", int(fp.format), fp.width, fp.height, fp.depth, fp.rowWidth);
                DkCopyBuf copy { static_cast<const Deko3DBuffer *>(src.buffer)->memory.gpuAddr() + fp.offset,
                    (fp.rowWidth / info.blockWidth) * info.blockBytes, 0 };
                DkImageView view = SubresourceView(dst);
                DkImageRect rect { dstX, dstY, dstZ, fp.width, fp.height, std::max(fp.depth, 1u) };
                dkCmdBufCopyBufferToImage(cmdbuf, &copy, &view, &rect, 0);
            }
            else if (dst.type == RenderTextureCopyType::PLACED_FOOTPRINT && src.type == RenderTextureCopyType::SUBRESOURCE)
            {
                const auto &fp = dst.placedFootprint;
                FormatInfo info = GetFormatInfo(fp.format);
                DkCopyBuf copy { static_cast<const Deko3DBuffer *>(dst.buffer)->memory.gpuAddr() + fp.offset,
                    (fp.rowWidth / info.blockWidth) * info.blockBytes, 0 };
                DkImageView view = SubresourceView(src);
                DkImageRect rect { 0, 0, 0, fp.width, fp.height, std::max(fp.depth, 1u) };
                if (srcBox != nullptr)
                    rect = { uint32_t(srcBox->left), uint32_t(srcBox->top), uint32_t(srcBox->front), uint32_t(srcBox->right - srcBox->left), uint32_t(srcBox->bottom - srcBox->top), uint32_t(srcBox->back - srcBox->front) };

                dkCmdBufCopyImageToBuffer(cmdbuf, &view, &rect, &copy, 0);
            }
            else if (dst.type == RenderTextureCopyType::SUBRESOURCE && src.type == RenderTextureCopyType::SUBRESOURCE)
            {
                auto *s = static_cast<const Deko3DTexture *>(src.texture);
                DkImageView srcView = SubresourceView(src);
                DkImageView dstView = SubresourceView(dst);
                uint32_t mip = src.subresource.mipLevel;
                DkImageRect srcRect { 0, 0, 0, MipExtent(s->desc.width, mip), MipExtent(s->desc.height, mip), 1 };
                if (srcBox != nullptr)
                    srcRect = { uint32_t(srcBox->left), uint32_t(srcBox->top), uint32_t(srcBox->front), uint32_t(srcBox->right - srcBox->left), uint32_t(srcBox->bottom - srcBox->top), std::max<uint32_t>(srcBox->back - srcBox->front, 1) };

                DkImageRect dstRect { dstX, dstY, dstZ, srcRect.width, srcRect.height, srcRect.depth };
                dkCmdBufCopyImage(cmdbuf, &srcView, &srcRect, &dstView, &dstRect, 0);
            }
            profileMark("copy");
        }

        void copyBuffer(const RenderBuffer *dst, const RenderBuffer *src) override
        {
            copied = true;
            trace("%s", __func__);
            auto *d = static_cast<const Deko3DBuffer *>(dst);
            auto *s = static_cast<const Deko3DBuffer *>(src);
            dkCmdBufCopyBuffer(cmdbuf, s->memory.gpuAddr(), d->memory.gpuAddr(), uint32_t(std::min(d->desc.size, s->desc.size)));
        }

        void copyTexture(const RenderTexture *dst, const RenderTexture *src) override
        {
            copied = true;
            trace("%s", __func__);
            auto *d = static_cast<const Deko3DTexture *>(dst);
            auto *s = static_cast<const Deko3DTexture *>(src);
            uint32_t mips = std::min(std::max(d->desc.mipLevels, 1u), std::max(s->desc.mipLevels, 1u));
            uint32_t layers = std::min(std::max(d->desc.arraySize, 1u), std::max(s->desc.arraySize, 1u));
            for (uint32_t layer = 0; layer < layers; layer++)
            {
                for (uint32_t mip = 0; mip < mips; mip++)
                {
                    copyTextureRegion(RenderTextureCopyLocation::Subresource(dst, mip, layer), RenderTextureCopyLocation::Subresource(src, mip, layer), 0, 0, 0, nullptr);
                }
            }
        }

        void resolveTexture(const RenderTexture *dst, const RenderTexture *src) override
        {
            copied = true;
            trace("%s", __func__);
            DkImageView srcView = static_cast<const Deko3DTexture *>(src)->makeView();
            DkImageView dstView = static_cast<const Deko3DTexture *>(dst)->makeView();
            dkCmdBufResolveImage(cmdbuf, &srcView, &dstView);
        }

        void resolveTextureRegion(const RenderTexture *dst, uint32_t, uint32_t, const RenderTexture *src, const RenderRect *, RenderResolveMode) override
        {
            copied = true;
            // shortcut: resolves the whole image; regions/modes are capabilities this backend doesn't report.
            resolveTexture(dst, src);
        }

        void buildBottomLevelAS(const RenderAccelerationStructure *, RenderBufferReference, const RenderBottomLevelASBuildInfo &) override { }
        void buildTopLevelAS(const RenderAccelerationStructure *, RenderBufferReference, RenderBufferReference, const RenderTopLevelASBuildInfo &) override { }
        void discardTexture(const RenderTexture *) override { }
        void resetQueryPool(const RenderQueryPool *, uint32_t, uint32_t) override { }
        void writeTimestamp(const RenderQueryPool *, uint32_t) override { }
    };

    // Swap chain.

    struct Deko3DSwapChain : RenderSwapChain
    {
        uint32_t width = 0, height = 0;

        DkDevice device;
        DkQueue queue;
        RenderSwapChainDesc desc;
        std::vector<std::unique_ptr<Deko3DTexture>> textures;
        DkSwapchain swapchain = nullptr;
        bool vsync = true;
        int outstanding = 0; // acquired but not yet presented (diagnostics)

        static bool isDocked() { return Config::DockedMode || appletGetOperationMode() == AppletOperationMode_Console; }

        Deko3DSwapChain(DkDevice device, DkQueue queue, const RenderSwapChainDesc &desc) : device(device), queue(queue), desc(desc)
        {
            // The boot text console draws to the same window; it has to let go before the swap chain binds it.
            SwitchBootConsoleExit();
            create();
        }

        void create()
        {
            width = isDocked() ? 1920 : 1280;
            height = width * 9 / 16;
            fprintf(stderr, "swapchain: %ux%u\n", width, height);

            // nwindow presents RGBA8; the game only ever renders into these, so its BGRA request is harmless.
            RenderTextureDesc textureDesc = RenderTextureDesc::ColorTarget(width, height, RenderFormat::R8G8B8A8_UNORM);
            uint32_t count = std::clamp(desc.textureCount, 2u, 3u);
            std::vector<const DkImage *> images;
            for (uint32_t i = 0; i < count; i++)
            {
                // CPU-visible so the images can start black: the heap memory behind them holds old data, which
                // would otherwise be on screen until the game's first frame.
                textures.push_back(std::make_unique<Deko3DTexture>(device, textureDesc, DkImageFlags_UsagePresent, DkMemBlockFlags_CpuUncached));
                if (void *cpu = textures.back()->memory.block ? dkMemBlockGetCpuAddr(textures.back()->memory.block) : nullptr)
                    memset(cpu, 0, dkMemBlockGetSize(textures.back()->memory.block));
                textures.back()->desc.format = desc.format;
                images.push_back(&textures.back()->image);
            }

            DkSwapchainMaker maker;
            dkSwapchainMakerDefaults(&maker, device, nwindowGetDefault(), images.data(), count);
            swapchain = dkSwapchainCreate(&maker);
            if (!vsync)
                dkSwapchainSetSwapInterval(swapchain, 0);
            // No display flip: the frame came out upside down because the vertex shaders carried DXC's Vulkan Y flip
            // (deko3d's clip space is Y-up); spirv_to_dksh.ps1 / engine_shader_to_dksh.ps1 undo it with --flip-vert-y.
        }

        ~Deko3DSwapChain() override { destroy(); }

        void destroy()
        {
            std::lock_guard lock(g_queueMutex);
            DkOpScope waitScope(DkOp_WaitIdle);
            dkQueueWaitIdle(queue);
            if (swapchain != nullptr)
                dkSwapchainDestroy(swapchain);
            swapchain = nullptr;
            textures.clear();
        }

        static constexpr uint32_t DiagX = 320, DiagY = 160, DiagWidth = 640, DiagHeight = 400, DiagShot = DiagWidth * DiagHeight * 4;
        static constexpr uint32_t DiagShots = std::size(DiagVariants) * DiagRepeats;
        Deko3DMemory diagMemory, diagCommands;
        DkCmdBuf diagCmdbuf = nullptr;
        uint32_t diagFrame = 0;
        void updateDiag(const Deko3DTexture *texture)
        {
            if (!g_switchDiagActive)
            {
                if (!g_switchDiagRequest.exchange(false))
                    return;

                if (!diagMemory.allocate(device, DiagShot * DiagShots, 0x1000, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached) ||
                    !diagCommands.allocate(device, 0x10000, 0x1000, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached))
                {
                    fprintf(stderr, "diag: no memory\n");
                    return;
                }

                DkCmdBufMaker maker;
                dkCmdBufMakerDefaults(&maker, device);
                diagCmdbuf = dkCmdBufCreate(&maker);
                dkCmdBufAddMemory(diagCmdbuf, diagCommands.block, diagCommands.offset, 0x10000);
                g_switchDiagActive = true;
                diagFrame = 0;
            }

            const uint32_t shot = diagFrame / DiagLatency;
            if (shot == DiagShots)
            {
                dkQueueWaitIdle(queue);
                dkCmdBufDestroy(diagCmdbuf);
                mkdir("sdmc:/switch/MarathonRecomp/diag", 0777);
                for (uint32_t i = 0; i < DiagShots; i++)
                {
                    char path[96];
                    snprintf(path, sizeof(path), "sdmc:/switch/MarathonRecomp/diag/%02u_v%02u.raw", i, DiagVariants[i / DiagRepeats]);
                    if (FILE *file = fopen(path, "wb"))
                    {
                        // Through cached memory: writing files straight from uncached memory took seconds each.
                        std::vector<uint8_t> pixels(diagMemory.cpuAddr() + i * DiagShot, diagMemory.cpuAddr() + (i + 1) * DiagShot);
                        fwrite(pixels.data(), 1, pixels.size(), file);
                        fclose(file);
                    }
                }
                diagMemory.release();
                diagCommands.release();
                g_diagVariant = 0;
                g_switchDiagActive = false;
                g_switchDiagRequest = false;
                fprintf(stderr, "diag: %u frames saved\n", shot);
                return;
            }

            g_diagVariant = DiagVariants[shot / DiagRepeats];
            if (g_diagVariant == 29) // frames don't overlap
                dkQueueWaitIdle(queue);
            if (diagFrame++ % DiagLatency != DiagLatency - 1)
                return;

            dkCmdBufBarrier(diagCmdbuf, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
            DkImageView view = texture->makeView();
            DkImageRect rect { DiagX, DiagY, 0, DiagWidth, DiagHeight, 1 };
            DkCopyBuf copy { diagMemory.gpuAddr() + shot * DiagShot, 0, 0 };
            dkCmdBufCopyImageToBuffer(diagCmdbuf, &view, &rect, &copy, 0);
            dkCmdBufBarrier(diagCmdbuf, DkBarrier_Full, DkInvalidateFlags_L2Cache);
            dkQueueSubmitCommands(queue, dkCmdBufFinishList(diagCmdbuf));
        }

        bool present(uint32_t textureIndex, RenderCommandSemaphore **waitSemaphores, uint32_t waitSemaphoreCount) override
        {
            const uint64_t now = armGetSystemTick(), last = g_lastPresent.exchange(now), frame = now - last;
            if (last != 0)
            {
                g_slowestFrame = std::max<uint64_t>(g_slowestFrame, frame);
                g_slowFrames += armTicksToNs(frame) > 20000000;
            }

            DkOpScope scope(DkOp_Present);
            std::lock_guard lock(g_queueMutex);
            for (uint32_t i = 0; i < waitSemaphoreCount; i++)
            {
                auto *s = static_cast<Deko3DCommandSemaphore *>(waitSemaphores[i]);
                if (s->signaled)
                    dkQueueWaitFence(queue, &s->fence);
            }

            updateDiag(textures[textureIndex].get());
            outstanding--;
            dkQueuePresentImage(queue, swapchain, int(textureIndex));
            return true;
        }

        void wait() override { }

        // The console was put into the dock or taken out. Called with the GPU idle and no image acquired.
        bool needsResize() const override { return (width == 1920) != isDocked(); }
        bool resize() override
        {
            destroy();
            create();
            return true;
        }

        void setVsyncEnabled(bool enabled) override
        {
            // The game calls this every frame; only touch the window when the setting changes.
            if (enabled == vsync)
                return;

            std::lock_guard lock(g_queueMutex);
            vsync = enabled;
            dkSwapchainSetSwapInterval(swapchain, enabled ? 1 : 0);
        }

        bool isVsyncEnabled() const override { return vsync; }
        uint32_t getWidth() const override { return width; }
        uint32_t getHeight() const override { return height; }
        RenderTexture *getTexture(uint32_t index) override { return index < textures.size() ? textures[index].get() : nullptr; }
        uint32_t getTextureCount() const override { return uint32_t(textures.size()); }

        bool acquireTexture(RenderCommandSemaphore *signalSemaphore, uint32_t *textureIndex) override
        {
            DkOpScope scope(DkOp_Acquire);
            std::lock_guard lock(g_queueMutex);
            if (outstanding > 0)
                fprintf(stderr, "swapchain: acquire with %d image(s) not presented\n", outstanding);
            outstanding++;
            int slot = dkQueueAcquireImage(queue, swapchain);
            if (slot < 0)
                return false;

            *textureIndex = uint32_t(slot);
            if (auto *s = static_cast<Deko3DCommandSemaphore *>(signalSemaphore))
            {
                dkQueueSignalFence(queue, &s->fence, false);
                s->signaled = true;
            }

            return true;
        }

        RenderWindow getWindow() const override { return desc.renderWindow; }
        bool isEmpty() const override { return false; }
        uint32_t getRefreshRate() const override { return 60; }
    };

    // On a GPU fault: how far each command list got (its last completed draws and the pending ones).
    void ReportGpuProgress()
    {
        std::lock_guard lock(g_commandListsMutex);
        for (const Deko3DCommandList *list : g_commandLists)
            list->reportProgress();
    }

    // Queue.

    struct Deko3DCommandQueue : RenderCommandQueue
    {
        DkDevice device;
        DkQueue queue = nullptr;

        Deko3DCommandQueue(DkDevice device, RenderCommandListType type) : device(device)
        {
            DkQueueMaker maker;
            dkQueueMakerDefaults(&maker, device);
            // Copy queues too: deko3d can route image copies through the 2D engine, which a compute-only queue may
            // not drive (suspected for glyphs missing from the 2048x2048 font page).
            maker.flags = DkQueueFlags_Graphics | DkQueueFlags_Compute | DkQueueFlags_MediumPrio;

            queue = dkQueueCreate(&maker);
        }

        ~Deko3DCommandQueue() override
        {
            std::lock_guard lock(g_queueMutex);
            if (queue != nullptr)
            {
                dkQueueWaitIdle(queue);
                dkQueueDestroy(queue);
            }
        }

        std::unique_ptr<RenderCommandList> createCommandList() override
        {
            return std::make_unique<Deko3DCommandList>(device);
        }

        std::unique_ptr<RenderSwapChain> createSwapChain(const RenderSwapChainDesc &desc) override
        {
            return std::make_unique<Deko3DSwapChain>(device, queue, desc);
        }

        void executeCommandLists(const RenderCommandList **commandLists, uint32_t commandListCount, RenderCommandSemaphore **waitSemaphores, uint32_t waitSemaphoreCount,
            RenderCommandSemaphore **signalSemaphores, uint32_t signalSemaphoreCount, RenderCommandFence *signalFence) override
        {
            DkOpScope scope(DkOp_Submit);
            std::lock_guard lock(g_queueMutex);
            for (uint32_t i = 0; i < waitSemaphoreCount; i++)
            {
                auto *s = static_cast<Deko3DCommandSemaphore *>(waitSemaphores[i]);
                if (s->signaled)
                    dkQueueWaitFence(queue, &s->fence);
            }

            for (uint32_t i = 0; i < commandListCount; i++)
                dkQueueSubmitCommands(queue, static_cast<const Deko3DCommandList *>(commandLists[i])->list);

            for (uint32_t i = 0; i < signalSemaphoreCount; i++)
            {
                auto *s = static_cast<Deko3DCommandSemaphore *>(signalSemaphores[i]);
                dkQueueSignalFence(queue, &s->fence, false);
                s->signaled = true;
            }

            if (auto *f = static_cast<Deko3DCommandFence *>(signalFence))
            {
                dkQueueSignalFence(queue, &f->fence, true);
                f->signaled = true;
            }

            dkQueueFlush(queue);

            static bool s_reported = false;
            if (ValidateSubmits && !s_reported)
            {
                DkFence done{};
                dkQueueSignalFence(queue, &done, true);
                dkQueueFlush(queue);
                DkResult waitResult = dkFenceWait(&done, -1);
                if (waitResult != DkResult_Success || dkQueueIsInErrorState(queue))
                {
                    s_reported = true;
                    fprintf(stderr, "deko3d: queue %p faulted (wait result %d) on a submit of %u command list(s):\n", (void *)queue, int(waitResult), commandListCount);
                    for (uint32_t i = 0; i < commandListCount; i++)
                        static_cast<const Deko3DCommandList *>(commandLists[i])->dumpTrace();
                }
            }
        }

        void waitForCommandFence(RenderCommandFence *fence) override
        {
            DkOpScope scope(DkOp_FenceWait);
            auto *f = static_cast<Deko3DCommandFence *>(fence);
            if (f->signaled)
                dkFenceWait(&f->fence, -1);
        }
    };

    struct Deko3DPool : RenderPool
    {
        DkDevice device;
        explicit Deko3DPool(DkDevice device) : device(device) { }
        std::unique_ptr<RenderBuffer> createBuffer(const RenderBufferDesc &desc) override { return std::make_unique<Deko3DBuffer>(device, desc); }
        std::unique_ptr<RenderTexture> createTexture(const RenderTextureDesc &desc) override { return std::make_unique<Deko3DTexture>(device, desc); }
    };

    // Device and interface.

    struct Deko3DDevice : RenderDevice
    {
        DkDevice device = nullptr;
        RenderDeviceCapabilities capabilities;
        RenderDeviceDescription description;

        Deko3DDevice()
        {
            DkDeviceMaker maker;
            dkDeviceMakerDefaults(&maker);
            // Without a callback deko3d breaks into the debugger (a crash report without the reason).
            maker.cbDebug = [](void *, const char *context, DkResult result, const char *message)
            {
                fprintf(stderr, "deko3d: %s: result %d: %s\n", context ? context : "?", int(result), message ? message : "");
            };
            // D3D conventions, like the game's Vulkan path (which flips the viewport): depth 0..1, y down.
            maker.flags = DkDeviceFlags_DepthZeroToOne | DkDeviceFlags_OriginUpperLeft;
            device = dkDeviceCreate(&maker);
            StartGpuWatchdog();

            capabilities.descriptorIndexing = true;
            capabilities.scalarBlockLayout = true;
            capabilities.bufferDeviceAddress = true;
            capabilities.samplerMirrorClampToEdge = true;
            capabilities.maxTextureSize = 16384;
            capabilities.triangleFan = true;
            capabilities.dynamicDepthBias = true;
            // Every buffer is CPU visible (UMA): vertex/index updates skip the staging buffer, copy submit and fence wait.
            capabilities.gpuUploadHeap = true;
            capabilities.uma = true;
            capabilities.packed16BitFormats = true;

            description.name = "NVIDIA Tegra X1 (deko3d)";
            description.type = RenderDeviceType::INTEGRATED;
            description.vendor = RenderDeviceVendor::NVIDIA;
        }

        ~Deko3DDevice() override
        {
            if (device != nullptr)
                dkDeviceDestroy(device);
        }

        bool isValid() const { return device != nullptr; }

        std::unique_ptr<RenderDescriptorSet> createDescriptorSet(const RenderDescriptorSetDesc &desc) override { return std::make_unique<Deko3DDescriptorSet>(device, desc); }
        std::unique_ptr<RenderShader> createShader(const void *data, uint64_t size, const char *, RenderShaderFormat) override { return std::make_unique<Deko3DShader>(device, data, size); }
        std::unique_ptr<RenderSampler> createSampler(const RenderSamplerDesc &desc) override { return std::make_unique<Deko3DSampler>(desc); }
        std::unique_ptr<RenderPipeline> createComputePipeline(const RenderComputePipelineDesc &desc) override { return std::make_unique<Deko3DPipeline>(desc); }
        std::unique_ptr<RenderPipeline> createGraphicsPipeline(const RenderGraphicsPipelineDesc &desc) override { return std::make_unique<Deko3DPipeline>(desc); }
        std::unique_ptr<RenderPipeline> createRaytracingPipeline(const RenderRaytracingPipelineDesc &, const RenderPipeline *) override { return nullptr; }
        std::unique_ptr<RenderCommandQueue> createCommandQueue(RenderCommandListType type) override { return std::make_unique<Deko3DCommandQueue>(device, type); }
        std::unique_ptr<RenderBuffer> createBuffer(const RenderBufferDesc &desc) override { return std::make_unique<Deko3DBuffer>(device, desc); }
        std::unique_ptr<RenderTexture> createTexture(const RenderTextureDesc &desc) override { return std::make_unique<Deko3DTexture>(device, desc); }
        std::unique_ptr<RenderAccelerationStructure> createAccelerationStructure(const RenderAccelerationStructureDesc &) override { return nullptr; }
        std::unique_ptr<RenderPool> createPool(const RenderPoolDesc &) override { return std::make_unique<Deko3DPool>(device); }
        std::unique_ptr<RenderPipelineLayout> createPipelineLayout(const RenderPipelineLayoutDesc &desc) override { return std::make_unique<Deko3DPipelineLayout>(desc); }
        std::unique_ptr<RenderCommandFence> createCommandFence() override { return std::make_unique<Deko3DCommandFence>(); }
        std::unique_ptr<RenderCommandSemaphore> createCommandSemaphore() override { return std::make_unique<Deko3DCommandSemaphore>(); }
        std::unique_ptr<RenderFramebuffer> createFramebuffer(const RenderFramebufferDesc &desc) override { return std::make_unique<Deko3DFramebuffer>(desc); }
        std::unique_ptr<RenderQueryPool> createQueryPool(uint32_t count) override { return std::make_unique<Deko3DQueryPool>(count); }
        void setBottomLevelASBuildInfo(RenderBottomLevelASBuildInfo &, const RenderBottomLevelASMesh *, uint32_t, bool, bool) override { }
        void setTopLevelASBuildInfo(RenderTopLevelASBuildInfo &, const RenderTopLevelASInstance *, uint32_t, bool, bool) override { }
        void setShaderBindingTableInfo(RenderShaderBindingTableInfo &, const RenderShaderBindingGroups &, const RenderPipeline *, RenderDescriptorSet **, uint32_t) override { }
        const RenderDeviceCapabilities &getCapabilities() const override { return capabilities; }
        const RenderDeviceDescription &getDescription() const override { return description; }

        RenderSampleCounts getSampleCountsSupported(RenderFormat) const override
        {
            // shortcut: MSAA off (3D scenes didn't show with the default MSAA 4x, and it's heavy for this GPU); re-enable once the MS render/resolve path is verified.
            return RenderSampleCount::COUNT_1;
        }

        bool beginCapture() override { return false; }
        bool endCapture() override { return false; }
    };

    struct Deko3DInterface : RenderInterface
    {
        RenderInterfaceCapabilities capabilities;
        std::vector<std::string> deviceNames { "NVIDIA Tegra X1 (deko3d)" };

        Deko3DInterface()
        {
            capabilities.shaderFormat = RenderShaderFormat::SPIRV;
        }

        std::unique_ptr<RenderDevice> createDevice(const std::string &) override
        {
            auto device = std::make_unique<Deko3DDevice>();
            return device->isValid() ? std::move(device) : nullptr;
        }

        const std::vector<std::string> &getDeviceNames() const override { return deviceNames; }
        const RenderInterfaceCapabilities &getCapabilities() const override { return capabilities; }
    };

    std::unique_ptr<RenderInterface> CreateDeko3DInterface()
    {
        return std::make_unique<Deko3DInterface>();
    }
}
