#include "ppc_context.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <user/config.h>

static void MarkPhysicsJob();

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
    // hkWorld::m_activeSimulationIslands and m_inactiveSimulationIslands sizes (api/hk330/hkWorld.h).
    const uint32_t active = PPC_LOAD_U32(ctx.r3.u32 + 0x3C);
    const uint32_t inactive = PPC_LOAD_U32(ctx.r3.u32 + 0x48);

    // Fewer, longer steps: changes how physics objects behave (stacks, fast bodies), so it is opt-in.
    if (const uint32_t rate = Config::PhysicsStepRate; rate >= 30 && rate <= 240)
        ctx.f2.f64 = double(float(1.0 / rate));
    if (ctx.f2.f64 > 0.0)
        g_switchPhysicsMilliSubsteps += uint64_t(ctx.f1.f64 / ctx.f2.f64 * 1000.0);

    MarkPhysicsJob();
    const auto start = std::chrono::steady_clock::now();
    __imp__sub_8282DA50(ctx, base);
    const uint64_t us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();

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
    std::atomic<uint64_t> stepUs, waitUs;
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
    const auto start = std::chrono::steady_clock::now();
    __imp__sub_82586A08(ctx, base);
    const uint64_t us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    t_currentJob = outer;

    if (job)
    {
        job->stepUs += us;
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

// Called with the perf line (plume_deko3d.cpp): one "jobs:" line, ms per frame, then resets.
void SwitchPrintJobStats(uint32_t frames)
{
    if (!frames)
        return;

    fprintf(stderr, "jobs (thread/job: step, waited ms per frame):");
    for (auto& j : s_jobs)
    {
        const uint32_t thread = j.thread.load(std::memory_order_relaxed);
        if (!thread)
            break;
        const uint32_t steps = j.steps.exchange(0);
        const uint64_t stepUs = j.stepUs.exchange(0), waitUs = j.waitUs.exchange(0);
        if (steps || waitUs)
            fprintf(stderr, " %08X/%08X%s: %.1f, %.1f;", thread, j.job.load(std::memory_order_relaxed), j.physics ? " physics" : "",
                stepUs / 1e3 / frames, waitUs / 1e3 / frames);
    }
    fputc('\n', stderr);
}
