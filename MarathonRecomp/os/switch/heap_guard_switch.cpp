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

// Memory that was never committed is not mapped: a garbage pointer must not be followed there.
static bool IsHeapAddress(uint32_t address)
{
    return address >= PPC_VIRTUAL_MEMORY_BEGIN && address < PPC_VIRTUAL_MEMORY_END && g_memory.IsVirtualCommitted(address);
}

// 128 bytes of guest memory from the start of place's cache line; nothing outside the guest's virtual heap.
void SwitchLogGuestMemory(uint8_t* base, const char* label, uint32_t place)
{
    if (!IsHeapAddress(place) || !IsHeapAddress((place & ~63) + 127))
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

// Is it really a segment (they carry a signature)? In run51 the "segment" came from the overwritten header of a block and
// pointed into the heap's own free lists: rebuilding a list there broke them.
static bool IsSegment(uint8_t* base, uint32_t segment)
{
    return IsHeapAddress(segment) && PPC_LOAD_U32(segment + 16) == 0xFFEEFFEE;
}

PPC_FUNC(sub_82533DB0); // takes an unused range record (r3 segment), makes more when there are none

// added, addedSize: a range that is decommitted already but only about to be put in the list. False: not a segment at all.
static bool CheckUncommittedRanges(PPCContext& ctx, uint8_t* base, uint32_t segment, uint32_t added, uint32_t addedSize)
{
    if (!IsSegment(base, segment))
    {
        fprintf(stderr, "heap: %08X is not a segment\n", segment);
        SwitchLogGuestMemory(base, "heap", segment);
        return false;
    }

    const uint32_t expected = PPC_LOAD_U32(segment + 52);
    uint32_t link = segment + 56, count = 0, end = PPC_LOAD_U32(segment + 40);
    uint32_t range = PPC_LOAD_U32(link);
    while (range != 0 && count < expected)
    {
        if (!IsHeapAddress(range) || (range & 15) != 0)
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
        return true;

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
    return true;
}

// Adds a range (r3 segment, r4 address, r5 size).
PPC_FUNC_IMPL(__imp__sub_82533F70);
PPC_FUNC(sub_82533F70)
{
    if (CheckUncommittedRanges(ctx, base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32))
        __imp__sub_82533F70(ctx, base);
}

// Commits memory from a range (r3 heap, r4 segment, r5 size, r6 wanted address).
PPC_FUNC_IMPL(__imp__sub_82534090);
PPC_FUNC(sub_82534090)
{
    if (CheckUncommittedRanges(ctx, base, ctx.r4.u32, 0, 0))
        __imp__sub_82534090(ctx, base);
    else
        ctx.r3.u64 = 0;
}

// Block header, 16 bytes: +0 size and +2 size of the block before (in 16 bytes, u16), +4 number of the segment,
// +5 flags: 1 used, 8 a separate allocation, 16 last before uncommitted memory. A free block has its links at +8.
// 0: fine, otherwise what is wrong with it.
static const char* BlockDamage(uint8_t* base, uint32_t heap, uint32_t block, uint32_t segment)
{
    if (!IsHeapAddress(block))
        return "not committed";

    const uint8_t flags = PPC_LOAD_U8(block + 5);
    if (PPC_LOAD_U16(block) == 0 || PPC_LOAD_U8(block + 4) >= 64 || PPC_LOAD_U32(heap + 96 + PPC_LOAD_U8(block + 4) * 4) != segment)
        return "bad header";

    if ((flags & 1) == 0)
    {
        for (const uint32_t i : { 0u, 4u })
        {
            const uint32_t link = PPC_LOAD_U32(block + 8 + i);
            if (!IsHeapAddress(link) || PPC_LOAD_U32(link + 4 - i) != block + 8)
                return "bad free list links";
        }
    }
    return nullptr;
}

static uint32_t SegmentOf(uint8_t* base, uint32_t heap, uint32_t block)
{
    for (uint32_t i = 0; i < 64; i++)
    {
        const uint32_t segment = PPC_LOAD_U32(heap + 96 + i * 4);
        if (segment != 0 && block >= PPC_LOAD_U32(segment + 40) && block < PPC_LOAD_U32(segment + 44))
            return segment;
    }
    return 0;
}

// The same for the block and the ones next to it.
static const char* DamageAround(uint8_t* base, uint32_t heap, uint32_t block, uint32_t segment)
{
    if (segment == 0)
        return "not in a segment";
    if (PPC_LOAD_U16(block) == 0 || PPC_LOAD_U8(block + 4) >= 64 || PPC_LOAD_U32(heap + 96 + PPC_LOAD_U8(block + 4) * 4) != segment)
        return "bad header";

    const uint32_t size = PPC_LOAD_U16(block), previousSize = PPC_LOAD_U16(block + 2);
    const uint32_t next = block + size * 16, previous = block - previousSize * 16;
    if ((PPC_LOAD_U8(block + 5) & 16) == 0 && (next >= PPC_LOAD_U32(segment + 44) || BlockDamage(base, heap, next, segment) != nullptr ||
        PPC_LOAD_U16(next + 2) != size))
        return "damaged block after it";

    // The first block follows the segment's own header.
    if (previousSize != 0 && block != PPC_LOAD_U32(segment + 40) && (previous < PPC_LOAD_U32(segment + 40) ||
        BlockDamage(base, heap, previous, segment) != nullptr || PPC_LOAD_U16(previous) != previousSize))
        return "damaged block before it";

    return nullptr;
}

// Joins a free block with the free ones next to it (r3 heap, r4 block), when freeing and when allocating new memory.
PPC_FUNC_IMPL(__imp__sub_82534320);
PPC_FUNC(sub_82534320)
{
    if (DamageAround(base, ctx.r3.u32, ctx.r4.u32, SegmentOf(base, ctx.r3.u32, ctx.r4.u32)) == nullptr)
        __imp__sub_82534320(ctx, base);
    else
        ctx.r3.u64 = ctx.r4.u64;
}

// Goes over the segment's blocks to the one before the damage: it is the one that was written past its end.
static void LogSegmentDamage(uint8_t* base, uint32_t heap, uint32_t segment, uint32_t freed)
{
    uint32_t before = 0, block = PPC_LOAD_U32(segment + 40);
    uint32_t beforeSize = PPC_LOAD_U16(block + 2); // the first block follows the segment's own header
    const uint32_t end = PPC_LOAD_U32(segment + 44);
    for (uint32_t range = PPC_LOAD_U32(segment + 56); block < end;)
    {
        const bool passed = before != 0 && before < freed && block > freed;
        if (passed || BlockDamage(base, heap, block, segment) != nullptr || PPC_LOAD_U16(block + 2) != beforeSize)
        {
            fprintf(stderr, "heap: %s %08X, after block %08X\n", passed ? "freed the middle of a block, next is" : "first damaged block is", block, before);
            SwitchLogGuestMemory(base, "heap before", before);
            SwitchLogGuestMemory(base, "heap before", block - 64);
            SwitchLogGuestMemory(base, "heap damaged", block + 64);
            return;
        }

        before = block;
        beforeSize = PPC_LOAD_U16(block);
        block += beforeSize * 16;
        if ((PPC_LOAD_U8(before + 5) & 16) != 0)
        {
            while (IsHeapAddress(range) && PPC_LOAD_U32(range + 4) < block)
                range = PPC_LOAD_U32(range);
            if (!IsHeapAddress(range))
                break;
            block = PPC_LOAD_U32(range + 4) + PPC_LOAD_U32(range + 8);
            beforeSize = 0;
        }
    }
    fprintf(stderr, "heap: the rest of the segment is fine\n");
}

// Frees a block (r3 heap, r4 flags, r5 memory). The game trusts the header, so an overwritten one spread the damage and the
// crash came later, elsewhere (run51). Now such a block, or one with a damaged neighbour, is logged and never freed.
PPC_FUNC(__imp__RtlEnterCriticalSection);
PPC_FUNC(__imp__RtlLeaveCriticalSection);
PPC_FUNC_IMPL(__imp__sub_82536420);
PPC_FUNC(sub_82536420)
{
    const uint32_t heap = ctx.r3.u32, flags = ctx.r4.u32, memory = ctx.r5.u32, block = memory - 16;
    if (memory == 0)
    {
        __imp__sub_82536420(ctx, base);
        return;
    }

    const bool lock = ((PPC_LOAD_U32(heap + 24) | flags) & 1) == 0;
    if (lock)
    {
        ctx.r3.u64 = PPC_LOAD_U32(heap + 1408);
        __imp__RtlEnterCriticalSection(ctx, base);
    }

    const char* damage = nullptr;
    uint32_t segment = 0;
    if (!IsHeapAddress(block) || (block & 15) != 0)
    {
        damage = "not heap memory";
    }
    else if ((PPC_LOAD_U8(block + 5) & 8) != 0)
    {
        const uint32_t next = PPC_LOAD_U32(block - 32), previous = PPC_LOAD_U32(block - 28);
        if (!IsHeapAddress(next) || !IsHeapAddress(previous) || PPC_LOAD_U32(next + 4) != block - 32 || PPC_LOAD_U32(previous) != block - 32)
            damage = "bad large block";
    }
    else
    {
        segment = SegmentOf(base, heap, block);
        damage = DamageAround(base, heap, block, segment);
        if (damage == nullptr && (PPC_LOAD_U8(block + 5) & 1) == 0)
            damage = "freed twice";
    }

    if (damage != nullptr)
    {
        static uint32_t s_reports; // under the heap's lock
        if (s_reports++ < 8)
        {
            uint32_t frames[12];
            SwitchHostStack(frames, 12);
            fprintf(stderr, "heap: free of %08X: %s, left allocated; by:", memory, damage);
            for (const uint32_t frame : frames)
                fprintf(stderr, " %X", frame);
            fputc('\n', stderr);
            SwitchLogGuestMemory(base, "heap freed", block);
            if (segment != 0)
                LogSegmentDamage(base, heap, segment, block);
        }
        ctx.r3.u64 = 1;
    }
    else
    {
        ctx.r3.u64 = heap;
        ctx.r4.u64 = flags;
        ctx.r5.u64 = memory;
        __imp__sub_82536420(ctx, base);
    }

    if (lock)
    {
        const uint64_t result = ctx.r3.u64;
        ctx.r3.u64 = PPC_LOAD_U32(heap + 1408);
        __imp__RtlLeaveCriticalSection(ctx, base);
        ctx.r3.u64 = result;
    }
}
