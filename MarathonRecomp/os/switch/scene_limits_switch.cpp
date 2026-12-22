#include "ppc_context.h"
#include <atomic>

// A scene numbers its objects from a pool of 4096 and keeps them in a table of 4096 pointers. When the numbers run out the
// pool answers 4096, the game does not check it and writes the pointer past the table, over the header of the next heap
// block; destroying the object writes a zero there. Wave Ocean gets there on the bridge, where the debris adds up (run52):
// the heap was damaged, and the game crashed or hung later in some other place. So give the scene more numbers.
//
// Scene: +180, +208, +236 pools of numbers (next, limit, freed ones) of the objects, lights and emitters (+144 list),
// +268, +300, +284 their tables (std::vector: +4 begin, +8 end), +316 number of objects. +176 tree of bounds, 4096 nodes.
static constexpr uint32_t GameLimit = 4096;
static constexpr uint32_t Limit = 16384; // the tree's node numbers end at 65535

static std::atomic<uint32_t> s_windowObjects, s_mostObjects, s_mostListed;

PPC_FUNC(sub_825C4208); // std::vector<uint32_t>::resize (r3 vector, r4 size, r5 value)

static void ResizeTable(PPCContext& ctx, uint8_t* base, uint32_t table, uint32_t limit)
{
    ctx.r3.u64 = table;
    ctx.r4.u64 = limit + 1; // one more for the "no number left" answer
    ctx.r5.u64 = 0;
    sub_825C4208(ctx, base);
}

// Creates a tree of bounds (r4 settings: +4 number of nodes).
PPC_FUNC_IMPL(__imp__sub_825B9388);
PPC_FUNC(sub_825B9388)
{
    if (PPC_LOAD_U32(ctx.r4.u32 + 4) == GameLimit)
        PPC_STORE_U32(ctx.r4.u32 + 4, Limit);
    __imp__sub_825B9388(ctx, base);
}

// Scene::Initialize: creates the tree and sets the limits of the pools.
PPC_FUNC_IMPL(__imp__sub_825903C8);
PPC_FUNC(sub_825903C8)
{
    const uint32_t scene = ctx.r3.u32;
    __imp__sub_825903C8(ctx, base);

    const uint64_t result = ctx.r3.u64;
    if ((result & 0xFF) == 0)
        return;

    ResizeTable(ctx, base, scene + 268, Limit);
    ResizeTable(ctx, base, scene + 284, Limit);
    ResizeTable(ctx, base, scene + 300, GameLimit); // the lights: the game made room for 1024 only
    PPC_STORE_U32(scene + 180 + 4, Limit);
    PPC_STORE_U32(scene + 236 + 4, Limit);
    ctx.r3.u64 = result;
}

// Scene::AddObject. Only counts, for the "phases" line: a level has several scenes, so take the fullest one.
PPC_FUNC_IMPL(__imp__sub_8258D360);
PPC_FUNC(sub_8258D360)
{
    const uint32_t scene = ctx.r3.u32;
    __imp__sub_8258D360(ctx, base);

    const uint32_t objects = PPC_LOAD_U32(scene + 316);
    for (auto* most : { &s_windowObjects, &s_mostObjects })
        if (objects > most->load(std::memory_order_relaxed)) // two threads at once can lose one, it is only a log
            most->store(objects, std::memory_order_relaxed);
}

// Adds an object to the level's list, a table of 2048 the game does not check either. Only counts (+64: next number).
PPC_FUNC_IMPL(__imp__sub_824583A8);
PPC_FUNC(sub_824583A8)
{
    const uint32_t list = ctx.r3.u32;
    __imp__sub_824583A8(ctx, base);

    const uint32_t listed = PPC_LOAD_U32(list + 64);
    if (listed > s_mostListed.load(std::memory_order_relaxed))
        s_mostListed.store(listed, std::memory_order_relaxed);
}

// The most objects in one scene since the last call and since the start; the most in the level's list since the start.
void SwitchSceneObjects(uint32_t& objects, uint32_t& most, uint32_t& listed)
{
    listed = s_mostListed.load(std::memory_order_relaxed);
    objects = s_windowObjects.exchange(0, std::memory_order_relaxed);
    most = s_mostObjects.load(std::memory_order_relaxed);
}
