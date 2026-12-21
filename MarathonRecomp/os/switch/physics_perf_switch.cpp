#include "ppc_context.h"
#include <atomic>
#include <chrono>

// Cost of the Havok step, for the perf line in plume_deko3d.cpp (summed here, reset there every 5 s).
// Islands are sampled before each step: active ones are simulated, sleeping ones cost nothing.
std::atomic<uint64_t> g_switchPhysicsStepUs, g_switchPhysicsSlowestStepUs;
std::atomic<uint32_t> g_switchPhysicsSteps, g_switchPhysicsActiveIslands, g_switchPhysicsMostActiveIslands, g_switchPhysicsInactiveIslands;

// hkWorld::stepDeltaTime(this, dt). More than one call per frame means the game is sub-stepping.
PPC_FUNC_IMPL(__imp__sub_8282DA50);
PPC_FUNC(sub_8282DA50)
{
    // hkWorld::m_activeSimulationIslands and m_inactiveSimulationIslands sizes (api/hk330/hkWorld.h).
    const uint32_t active = PPC_LOAD_U32(ctx.r3.u32 + 0x3C);
    const uint32_t inactive = PPC_LOAD_U32(ctx.r3.u32 + 0x48);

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
