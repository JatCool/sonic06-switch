#include "ppc_context.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <os/switch/libnx.h>
#include <user/config.h>

static void MarkPhysicsJob();
void SwitchCheckHavokWorld(uint8_t* base, uint32_t world, const char* when, bool bodies); // havok_guard_switch.cpp

// CPU time of the calling thread: a step much longer than this was descheduled or blocked, not computing.
static uint64_t ThreadCpuTicks()
{
    static const InfoType s_type = hosversionAtLeast(13, 0, 0) ? InfoType_ThreadTickCount : InfoType_ThreadTickCountDeprecated;
    u64 ticks = 0;
    svcGetInfo(&ticks, s_type, CUR_THREAD_HANDLE, UINT64_MAX); // all cores
    return ticks;
}

static double TicksToMs(uint64_t ticks)
{
    return armTicksToNs(ticks) / 1e6;
}

// Phases of the Havok step (inclusive: the solver runs inside integrate, broadphase and narrowphase inside collide).
enum StepPhase { Integrate, Solver, Collide, Broadphase, Narrowphase, Toi, StepPhaseCount };
static constexpr const char* StepPhaseNames[StepPhaseCount] = { "integrate", "solver", "collide", "broadphase", "narrowphase", "toi" };

struct StepTimes
{
    uint64_t total, cpu, phases[StepPhaseCount];
};

// The step running on this thread; null elsewhere, so phases reached outside stepDeltaTime are not counted.
static thread_local StepTimes* t_step;

extern std::atomic<uint32_t> g_switchDraws; // gpu/video.cpp
extern std::atomic<uint64_t> g_switchMainGuestWaitUs;

enum MainPhase { ModeUpdate, TaskTree, MainPhaseCount };

// Since the last perf line. Locked a few times a frame.
static std::mutex s_windowMutex;
static struct PhysicsWindow
{
    StepTimes sum, slowest;
    uint64_t steps, bodies, constrainedIslands;
    uint32_t mostBodies, largestIsland;
    uint64_t mainTicks[MainPhaseCount], mainWaitUs[MainPhaseCount];
} s_window;

#define STEP_PHASE(function, phase) \
    PPC_FUNC_IMPL(__imp__##function); \
    PPC_FUNC(function) \
    { \
        StepTimes* step = t_step; \
        const uint64_t start = armGetSystemTick(); \
        __imp__##function(ctx, base); \
        if (step) \
            step->phases[phase] += armGetSystemTick() - start; \
    }

STEP_PHASE(sub_82837988, Integrate)
STEP_PHASE(sub_8284B5B0, Solver)
STEP_PHASE(sub_8286D470, Collide)
STEP_PHASE(sub_8286BBD0, Broadphase)
STEP_PHASE(sub_8286B7E0, Narrowphase)
STEP_PHASE(sub_8286A4B0, Toi)

// Phases of the main thread's frame (sub_825EA610); the waits for game jobs inside them are counted apart.
#define MAIN_PHASE(function, phase) \
    PPC_FUNC_IMPL(__imp__##function); \
    PPC_FUNC(function) \
    { \
        const uint64_t start = armGetSystemTick(), waitStart = g_switchMainGuestWaitUs; \
        __imp__##function(ctx, base); \
        const uint64_t ticks = armGetSystemTick() - start, waitEnd = g_switchMainGuestWaitUs; \
        std::lock_guard lock(s_windowMutex); \
        s_window.mainTicks[phase] += ticks; \
        s_window.mainWaitUs[phase] += waitEnd > waitStart ? waitEnd - waitStart : 0; /* the perf line resets it */ \
    }

MAIN_PHASE(sub_82581850, ModeUpdate)
MAIN_PHASE(sub_82581D50, TaskTree)

// Cost of the Havok step, for the perf line in plume_deko3d.cpp (summed here, reset there every 5 s).
// Islands are sampled before each step: active ones are simulated, sleeping ones cost nothing.
std::atomic<uint64_t> g_switchPhysicsStepUs, g_switchPhysicsSlowestStepUs;
std::atomic<uint32_t> g_switchPhysicsSteps, g_switchPhysicsActiveIslands, g_switchPhysicsMostActiveIslands, g_switchPhysicsInactiveIslands;

// Havok steps the world accumulates, in thousandths of a step: frame dt / step dt.
std::atomic<uint64_t> g_switchPhysicsMilliSubsteps;

// hkWorld::stepDeltaTime(this, f1 = frame dt, f2 = step dt), called once per frame by WorldHavok::Update
// (sub_82587AA8) with f2 = 1/120 (0x820464AC). Inside (sub_8286E310) the world adds f1 to its clock and runs
// whole steps of f2 until it catches up. The game's frame dt is fixed (1/60), so it is always 2 steps a frame.
PPC_FUNC_IMPL(__imp__sub_8282DA50);
PPC_FUNC(sub_8282DA50)
{
    const uint32_t world = ctx.r3.u32;
    SwitchCheckHavokWorld(base, world, "before the step", true);

    // hkWorld::m_activeSimulationIslands and m_inactiveSimulationIslands sizes (api/hk330/hkWorld.h).
    const uint32_t active = PPC_LOAD_U32(ctx.r3.u32 + 0x3C);
    const uint32_t inactive = PPC_LOAD_U32(ctx.r3.u32 + 0x48);

    // Fewer, longer steps: changes how physics objects behave: at 60 the Wave Ocean bridge (orca chase) was gone
    // in 3 of 4 runs, at 120 never. For experiments only.
    if (const uint32_t rate = Config::PhysicsStepRate; rate >= 30 && rate <= 240)
        ctx.f2.f64 = double(float(1.0 / rate));
    if (ctx.f2.f64 > 0.0)
        g_switchPhysicsMilliSubsteps += uint64_t(ctx.f1.f64 / ctx.f2.f64 * 1000.0);

    // hkSimulationIsland: +0x40 = number of bodies, +0x0C = 0 when nothing in it is constrained.
    uint32_t bodies = 0, largestIsland = 0, constrainedIslands = 0;
    const uint32_t islands = PPC_LOAD_U32(ctx.r3.u32 + 0x38);
    for (uint32_t i = 0; i < active; i++)
    {
        const uint32_t island = PPC_LOAD_U32(islands + i * 4);
        const uint32_t count = PPC_LOAD_U32(island + 0x40);
        bodies += count;
        largestIsland = std::max(largestIsland, count);
        constrainedIslands += PPC_LOAD_U32(island + 0x0C) != 0;
    }

    MarkPhysicsJob();
    StepTimes step{};
    const uint64_t cpuStart = ThreadCpuTicks(), startTick = armGetSystemTick();
    t_step = &step;
    // Flush denormals for the whole step, as the console's VMX does: the recompiled code no longer switches FPCR
    // around every VMX/FPU mix (ppc_context.h). Not outside the step: FZ would zero small integers copied with lfs/stfs.
    const uint32_t csr = ctx.fpscr.csr;
    ctx.fpscr.csr |= ctx.fpscr.FlushMask;
    ctx.fpscr.setcsr(ctx.fpscr.csr);
    __imp__sub_8282DA50(ctx, base);
    ctx.fpscr.csr = csr;
    ctx.fpscr.setcsr(csr);
    t_step = nullptr;
    step.total = armGetSystemTick() - startTick;
    step.cpu = ThreadCpuTicks() - cpuStart;
    const uint64_t us = armTicksToNs(step.total) / 1000;
    SwitchCheckHavokWorld(base, world, "after the step", true);

    {
        std::lock_guard lock(s_windowMutex);
        s_window.sum.total += step.total;
        s_window.sum.cpu += step.cpu;
        for (uint32_t i = 0; i < StepPhaseCount; i++)
            s_window.sum.phases[i] += step.phases[i];
        if (step.total > s_window.slowest.total)
            s_window.slowest = step;
        s_window.steps++;
        s_window.bodies += bodies;
        s_window.mostBodies = std::max(s_window.mostBodies, bodies);
        s_window.largestIsland = std::max(s_window.largestIsland, largestIsland);
        s_window.constrainedIslands += constrainedIslands;
    }

    g_switchPhysicsStepUs += us;
    g_switchPhysicsSteps++;
    g_switchPhysicsActiveIslands += active;
    g_switchPhysicsInactiveIslands += inactive;
    // Only the physics thread writes these two.
    if (us > g_switchPhysicsSlowestStepUs.load(std::memory_order_relaxed))
        g_switchPhysicsSlowestStepUs = us;
    if (active > g_switchPhysicsMostActiveIslands.load(std::memory_order_relaxed))
        g_switchPhysicsMostActiveIslands = active;
}

// Per game thread (SoX::Thread, api/Sonicteam/SoX/Thread.h): how long its job runs and how long others wait for it.
// Tells which job the main thread waits on, and whether the Havok step is that job ("physics" below).
struct SwitchJobStats
{
    std::atomic<uint32_t> thread, job, steps;
    std::atomic<uint64_t> stepUs, cpuTicks, waitUs;
    std::atomic<bool> physics;
};
static SwitchJobStats s_jobs[64];
static thread_local SwitchJobStats* t_currentJob;

static SwitchJobStats* FindJob(uint32_t thread)
{
    for (auto& j : s_jobs)
    {
        uint32_t expected = 0;
        // A failed exchange leaves the slot's owner in expected: it may be the same thread, added concurrently.
        if (j.thread.compare_exchange_strong(expected, thread) || expected == thread)
            return &j;
    }
    return nullptr; // shortcut: only the first 64 threads are tracked, enough for the perf line
}

static void MarkPhysicsJob()
{
    if (t_currentJob)
        t_currentJob->physics.store(true, std::memory_order_relaxed);
}

// Thread::Step(this): runs vtable[3](this, dt) once, on the worker thread.
PPC_FUNC_IMPL(__imp__sub_82586A08);
PPC_FUNC(sub_82586A08)
{
    SwitchJobStats* job = FindJob(ctx.r3.u32);
    if (job)
        job->job = PPC_LOAD_U32(PPC_LOAD_U32(ctx.r3.u32) + 12);

    SwitchJobStats* outer = t_currentJob;
    t_currentJob = job;
    const uint64_t cpuStart = ThreadCpuTicks();
    const auto start = std::chrono::steady_clock::now();
    __imp__sub_82586A08(ctx, base);
    const uint64_t us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    t_currentJob = outer;

    if (job)
    {
        job->stepUs += us;
        job->cpuTicks += ThreadCpuTicks() - cpuStart;
        job->steps++;
    }
}

// Thread::Await(this): waits for the end event of the thread's step.
PPC_FUNC_IMPL(__imp__sub_82586AC0);
PPC_FUNC(sub_82586AC0)
{
    SwitchJobStats* job = FindJob(ctx.r3.u32);
    const auto start = std::chrono::steady_clock::now();
    __imp__sub_82586AC0(ctx, base);
    if (job)
        job->waitUs += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
}

static void PrintStep(const char* name, const StepTimes& step, uint64_t count)
{
    fprintf(stderr, "%s %.1f ms, cpu %.1f (", name, TicksToMs(step.total) / count, TicksToMs(step.cpu) / count);
    for (uint32_t i = 0; i < StepPhaseCount; i++)
        fprintf(stderr, "%s%s %.1f", i ? ", " : "", StepPhaseNames[i], TicksToMs(step.phases[i]) / count);
    fputs(")", stderr);
}

void SwitchTakeWalkStats(uint32_t& walked, uint32_t& foretold); // guest_math_switch.cpp
void SwitchSceneObjects(uint32_t& objects, uint32_t& most, uint32_t& listed); // scene_limits_switch.cpp
void SwitchBridgeHits(uint32_t& broken, uint32_t& ignored); // bridge_switch.cpp

// Called with the perf line: the "phases" line, then resets.
void SwitchPrintPhaseStats(uint32_t frames)
{
    PhysicsWindow w;
    {
        std::lock_guard lock(s_windowMutex);
        w = s_window;
        s_window = {};
    }
    const uint32_t draws = g_switchDraws.exchange(0);
    uint32_t walked, foretold;
    SwitchTakeWalkStats(walked, foretold);
    uint32_t objects, mostObjects, listed;
    SwitchSceneObjects(objects, mostObjects, listed);
    uint32_t bridgeBroken, bridgeIgnored;
    SwitchBridgeHits(bridgeBroken, bridgeIgnored);
    if (!frames)
        return;

    fprintf(stderr, "phases: main per frame: modes %.1f (of it waiting %.1f) tasks %.1f (of it waiting %.1f) ms, draws %u, long lists %u nodes (%u foretold), scene objects %u (most %u), level list %u, bridge: broken %u, rubble hits ignored %u",
        TicksToMs(w.mainTicks[ModeUpdate]) / frames, w.mainWaitUs[ModeUpdate] / 1e3 / frames,
        TicksToMs(w.mainTicks[TaskTree]) / frames, w.mainWaitUs[TaskTree] / 1e3 / frames, draws / frames, walked / frames, foretold / frames, objects, mostObjects, listed,
        bridgeBroken, bridgeIgnored);
    if (w.steps)
    {
        PrintStep("; physics call", w.sum, w.steps);
        PrintStep("; slowest", w.slowest, 1);
        fprintf(stderr, "; bodies %.0f (most %u, largest island %u), constrained islands %.0f",
            double(w.bodies) / w.steps, w.mostBodies, w.largestIsland, double(w.constrainedIslands) / w.steps);
    }
    fputc('\n', stderr);
}

// Called with the perf line (plume_deko3d.cpp): one "jobs:" line, ms per frame, then resets.
void SwitchPrintJobStats(uint32_t frames)
{
    if (!frames)
        return;

    fprintf(stderr, "jobs (thread/job: step, cpu, waited ms per frame):");
    for (auto& j : s_jobs)
    {
        const uint32_t thread = j.thread.load(std::memory_order_relaxed);
        if (!thread)
            break;
        const uint32_t steps = j.steps.exchange(0);
        const uint64_t stepUs = j.stepUs.exchange(0), cpuTicks = j.cpuTicks.exchange(0), waitUs = j.waitUs.exchange(0);
        if (steps && (stepUs + waitUs) / frames >= 50) // idle workers only made the line long
            fprintf(stderr, " %08X/%08X%s: %.1f, %.1f, %.1f;", thread, j.job.load(std::memory_order_relaxed), j.physics ? " physics" : "",
                stepUs / 1e3 / frames, TicksToMs(cpuTicks) / frames, waitUs / 1e3 / frames);
    }
    fputc('\n', stderr);
}
