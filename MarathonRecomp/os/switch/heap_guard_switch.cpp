#include "ppc_context.h"
#include <kernel/memory.h>
#include <cstdio>

// The guest heap (RtlHeap) keeps the decommitted ranges of a segment in a list sorted by address. In run45 something
// had overwritten that list and the game hung walking it in circles, holding the heap lock. The heap's own code is
// not the cause (18 million random operations on PC), the culprit is unknown: so before the two functions that walk the
// list, check it; if it is damaged, log it and rebuild it from the pages that are really committed.
//
// Segment: +24 heap, +28 largest range, +40 first block, +44 end, +52 number of ranges, +56 list.
// Range: next, address, size, -. Heap: +76 unused range records.
extern "C" char _start[];

// 128 bytes of guest memory from the start of place's cache line; nothing outside the guest's virtual heap.
void SwitchLogGuestMemory(uint8_t* base, const char* label, uint32_t place)
{
    if (place < 0x40000000 || place >= 0x70000000)
        return;

    fprintf(stderr, "%s: %08X:", label, place & ~63);
    for (uint32_t i = 0; i < 128; i += 4)
        fprintf(stderr, " %08X", PPC_LOAD_U32((place & ~63) + i));
    fputc('\n', stderr);
}

// Return addresses of the calling thread as module offsets, innermost first; unused ones are 0.
void SwitchHostStack(uint32_t* frames, uint32_t count)
{
    const uint64_t first = uint64_t(__builtin_frame_address(0));
    uint64_t fp = first;
    for (uint32_t i = 0; i < count; i++)
    {
        const uint64_t* record = reinterpret_cast<const uint64_t*>(fp);
        frames[i] = record == nullptr ? 0 : uint32_t(record[1] - uint64_t(_start));
        // Records only go up the stack; anything else is its end.
        fp = record != nullptr && record[0] > fp && record[0] - first < 0x100000 && (record[0] & 15) == 0 ? record[0] : 0;
    }
}

PPC_FUNC(sub_82533DB0); // takes an unused range record (r3 segment), makes more when there are none

// added, addedSize: a range that is decommitted already but only about to be put in the list.
static void CheckUncommittedRanges(PPCContext& ctx, uint8_t* base, uint32_t segment, uint32_t added, uint32_t addedSize)
{
    const uint32_t expected = PPC_LOAD_U32(segment + 52);
    uint32_t link = segment + 56, count = 0, end = PPC_LOAD_U32(segment + 40);
    uint32_t range = PPC_LOAD_U32(link);
    while (range != 0 && count < expected)
    {
        if (range < 0x40000000 || range >= 0x70000000 || (range & 15) != 0)
            break;

        const uint32_t address = PPC_LOAD_U32(range + 4), size = PPC_LOAD_U32(range + 8);
        if (address < end || size == 0 || size > PPC_LOAD_U32(segment + 44) - address)
            break;

        end = address + size;
        link = range;
        range = PPC_LOAD_U32(range);
        count++;
    }

    if (range == 0 && count == expected)
        return;

    fprintf(stderr, "heap: segment %08X: list of uncommitted ranges is damaged after %u of %u, link %08X -> %08X\n",
        segment, count, expected, link, range);
    for (const uint32_t place : { link, range })
        SwitchLogGuestMemory(base, "heap", place);

    // The unused records share memory with the damaged ones: forget them all, the heap commits a new block of them.
    PPC_STORE_U32(PPC_LOAD_U32(segment + 24) + 76, 0);
    PPC_STORE_U32(segment + 56, 0);
    uint32_t largest = 0;
    count = 0;
    link = segment + 56;
    const PPCContext saved = ctx;
    const uint32_t segmentEnd = PPC_LOAD_U32(segment + 44);
    for (uint32_t page = (PPC_LOAD_U32(segment + 40) + 0xFFFF) & ~0xFFFF; page < segmentEnd;)
    {
        uint32_t size = 0;
        while (page + size < segmentEnd && page + size - added >= addedSize && !g_memory.IsVirtualCommitted(page + size))
            size += 0x10000;

        if (size == 0)
        {
            page += 0x10000;
            continue;
        }

        ctx.r3.u64 = segment;
        sub_82533DB0(ctx, base);
        const uint32_t record = ctx.r3.u32;
        if (record == 0)
            break;

        PPC_STORE_U32(record, 0);
        PPC_STORE_U32(record + 4, page);
        PPC_STORE_U32(record + 8, size);
        PPC_STORE_U32(link, record);
        link = record;
        largest = size > largest ? size : largest;
        page += size;
        count++;
    }
    ctx = saved;
    PPC_STORE_U32(segment + 28, largest);
    PPC_STORE_U32(segment + 52, count);
    fprintf(stderr, "heap: rebuilt the list, %u ranges\n", count);
}

// Adds a range (r3 segment, r4 address, r5 size).
PPC_FUNC_IMPL(__imp__sub_82533F70);
PPC_FUNC(sub_82533F70)
{
    CheckUncommittedRanges(ctx, base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
    __imp__sub_82533F70(ctx, base);
}

// Commits memory from a range (r3 heap, r4 segment, r5 size, r6 wanted address).
PPC_FUNC_IMPL(__imp__sub_82534090);
PPC_FUNC(sub_82534090)
{
    CheckUncommittedRanges(ctx, base, ctx.r4.u32, 0, 0);
    __imp__sub_82534090(ctx, base);
}
