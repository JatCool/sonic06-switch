#include "ppc_context.h"
#include <cstdio>

// In run49 the list of active Havok islands held an object that was no longer an island: its "number of bodies" was a
// pointer, and splitting it filled 390 MB of guest memory until the pool ran out. Who frees or overwrites it is unknown.
// So the list is checked before and after every step (before: damaged by the game's own code between the steps, after:
// by the step) and before the islands are split. An object that is not an island is logged and taken off the list.
//
// hkWorld: +56 active islands, +80 dirty islands (hkArray: data, size, capacity).
// hkSimulationIsland: +0 vtable, +28 world, +32 index in its list, +60 bodies (hkArray).
// hkEntity: +88 motion, +92 island, +148 index in the island.
static constexpr uint32_t IslandVtable = 0x8207D818; // set by the constructor (sub_82843998)
static constexpr uint32_t MostBodies = 0x4000;       // the index is 16 bits; the game's largest islands have hundreds

void SwitchLogGuestMemory(uint8_t* base, const char* label, uint32_t place); // heap_guard_switch.cpp
void SwitchHostStack(uint32_t* frames, uint32_t count);

// The last islands destroyed, and by whom. Not locked: a torn record only spoils a line in the log.
static struct { uint32_t island, frames[10]; } s_destroyed[64];
static uint32_t s_destroyedCount;

PPC_FUNC_IMPL(__imp__sub_828434F8); // ~hkSimulationIsland
PPC_FUNC(sub_828434F8)
{
    auto& record = s_destroyed[s_destroyedCount++ % 64];
    record.island = ctx.r3.u32;
    SwitchHostStack(record.frames, 10);
    __imp__sub_828434F8(ctx, base);
}

static bool IsHeapObject(uint32_t address)
{
    return address >= 0x40000000 && address < 0x70000000 && (address & 3) == 0;
}

static bool IsIsland(uint8_t* base, uint32_t world, uint32_t island)
{
    return IsHeapObject(island) && PPC_LOAD_U32(island) == IslandVtable && PPC_LOAD_U32(island + 28) == world &&
        PPC_LOAD_U32(island + 64) < MostBodies && (PPC_LOAD_U32(island + 64) == 0 || IsHeapObject(PPC_LOAD_U32(island + 60)));
}

static bool IsBodyOf(uint8_t* base, uint32_t island, uint32_t index, uint32_t body)
{
    if (!IsHeapObject(body) || PPC_LOAD_U32(body + 92) != island || PPC_LOAD_U16(body + 148) != index)
        return false;

    const uint32_t motion = PPC_LOAD_U32(body + 88);
    return IsHeapObject(motion) && PPC_LOAD_U32(motion) >> 24 == 0x82 && PPC_LOAD_U32(body) >> 24 == 0x82;
}

void SwitchCheckHavokWorld(uint8_t* base, uint32_t world, const char* when, bool bodies)
{
    static uint32_t s_islandReports, s_bodyReports; // only the physics thread steps the world
    const uint32_t islands = PPC_LOAD_U32(world + 56);
    for (uint32_t i = PPC_LOAD_U32(world + 60); i-- > 0;)
    {
        const uint32_t island = PPC_LOAD_U32(islands + i * 4);
        if (IsIsland(base, world, island))
        {
            const uint32_t data = PPC_LOAD_U32(island + 60), count = bodies ? PPC_LOAD_U32(island + 64) : 0;
            for (uint32_t b = 0; b < count; b++)
            {
                const uint32_t body = PPC_LOAD_U32(data + b * 4);
                if (IsBodyOf(base, island, b, body) || s_bodyReports >= 16)
                    continue;

                s_bodyReports++;
                fprintf(stderr, "havok: %s: island %08X: body %u of %u is damaged: %08X\n", when, island, b, count, body);
                SwitchLogGuestMemory(base, "havok body", body);
                if (IsHeapObject(body))
                {
                    SwitchLogGuestMemory(base, "havok body", body + 128);
                    SwitchLogGuestMemory(base, "havok motion", PPC_LOAD_U32(body + 88));
                }
            }
            continue;
        }

        if (s_islandReports++ < 16)
        {
            fprintf(stderr, "havok: %s: active island %u of %u is not an island: %08X, dropped\n", when, i, PPC_LOAD_U32(world + 60), island);
            SwitchLogGuestMemory(base, "havok island", island);
            for (uint32_t n = 1; n <= 64 && n <= s_destroyedCount; n++)
            {
                const auto& record = s_destroyed[(s_destroyedCount - n) % 64];
                if (record.island != island)
                    continue;

                fprintf(stderr, "havok: destroyed %u islands ago by:", n);
                for (const uint32_t frame : record.frames)
                    fprintf(stderr, " +0x%x", frame);
                fputc('\n', stderr);
                break;
            }
        }

        // As Havok's own removal (sub_828401D8): the last island takes the place, the dirty list gets a hole.
        const uint32_t count = PPC_LOAD_U32(world + 60) - 1, last = PPC_LOAD_U32(islands + count * 4);
        PPC_STORE_U32(islands + i * 4, last);
        if (i != count)
            PPC_STORE_U16(last + 32, i);
        PPC_STORE_U32(world + 60, count);
        const uint32_t dirty = PPC_LOAD_U32(world + 80);
        for (uint32_t d = 0; d < PPC_LOAD_U32(world + 84); d++)
        {
            if (PPC_LOAD_U32(dirty + d * 4) == island)
                PPC_STORE_U32(dirty + d * 4, 0);
        }
    }
}

// Splits the islands that fell apart (r3 world); fills arrays as long as the island's number of bodies.
PPC_FUNC_IMPL(__imp__sub_82841F50);
PPC_FUNC(sub_82841F50)
{
    SwitchCheckHavokWorld(base, ctx.r3.u32, "before splitting", false);
    __imp__sub_82841F50(ctx, base);
}
