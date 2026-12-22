#include "ppc_context.h"
#include <atomic>
#include <cstring>

// The bridge of Wave Ocean (33 breakable physics objects) was sometimes gone before Sonic got there (run41, 54, 56, 58).
// A cliff next to it (wvo_obj_cliffB) falls apart into animated pieces, and any of them that touches a pile of the bridge
// counts as a hit, which breaks that section (run58). It shows after a restart from the checkpoint. So the bridge ignores
// the pieces of a cliff: only the orca breaks it.
//
// Physics object: +32 its message receiver, +92 parameters (+8 name, a std::string).
static constexpr uint32_t AnimationPartVtable = 0x8201134C; // ObjectPhysicsAnimationPart

static std::atomic<uint32_t> s_broken, s_ignored; // sections, for the "phases" line

static bool IsBridge(const uint8_t* base, uint32_t object)
{
    const auto isHeap = [](uint32_t address) { return address >= 0x40000000 && address < 0x70000000; };
    const uint32_t parameters = isHeap(object) ? PPC_LOAD_U32(object + 92) : 0;
    if (!isHeap(parameters))
        return false;

    const uint32_t name = PPC_LOAD_U32(parameters + 8 + 24) < 16 ? parameters + 8 + 4 : PPC_LOAD_U32(parameters + 8 + 4);
    return isHeap(name) && strncmp(reinterpret_cast<const char*>(base + name), "wvo_bridge", 10) == 0;
}

// Damage to a physics object (r3: +0 its receiver, +4 strength left; r4 message: +8 who).
PPC_FUNC_IMPL(__imp__sub_82287290);
PPC_FUNC(sub_82287290)
{
    const uint32_t health = ctx.r3.u32, who = PPC_LOAD_U32(ctx.r4.u32 + 8);
    if (!IsBridge(base, PPC_LOAD_U32(health) - 32))
    {
        __imp__sub_82287290(ctx, base);
        return;
    }

    if (who != 0 && PPC_LOAD_U32(who) == AnimationPartVtable)
    {
        s_ignored.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    const int32_t before = int32_t(PPC_LOAD_U32(health + 4));
    __imp__sub_82287290(ctx, base);
    if (before > 0 && int32_t(PPC_LOAD_U32(health + 4)) <= 0)
        s_broken.fetch_add(1, std::memory_order_relaxed);
}

// Since the start: sections of the bridge broken, hits by cliff pieces ignored.
void SwitchBridgeHits(uint32_t& broken, uint32_t& ignored)
{
    broken = s_broken.load(std::memory_order_relaxed);
    ignored = s_ignored.load(std::memory_order_relaxed);
}
