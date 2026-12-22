#include "ppc_context.h"
#include <arm/neon.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <mutex>
#include <vector>
#include <zlib.h>

// Native versions of the guest's hottest math leaves. Recompiled, a matrix product is 16 emulated vmsumfp (~50
// instructions each) and together these took ~14% of the city's critical path. Callers only use the memory result.

static inline simde_float32x4_t LoadGuestVec4(const uint8_t* base, uint32_t address)
{
    return simde_vreinterpretq_f32_u8(simde_vrev32q_u8(simde_vld1q_u8(base + address)));
}

static inline void StoreGuestVec4(uint8_t* base, uint32_t address, simde_float32x4_t value)
{
    simde_vst1q_u8(base + (address & ~0xF), simde_vrev32q_u8(simde_vreinterpretq_u8_f32(value)));
}

static inline simde_float64x2_t TruncateToFloat(simde_float64x2_t value)
{
    return simde_vreinterpretq_f64_u64(simde_vandq_u64(simde_vreinterpretq_u64_f64(value), simde_vdupq_n_u64(~0x1FFFFFFFull)));
}

// *result = a * b (row vectors). The products are exact in doubles, and the sum is truncated to a float as vmsumfp does:
// within 1 ulp of it unless terms cancel (the guest drops low bits of each term, this does not).
static inline void MultiplyMatrix(uint8_t* base, uint32_t result, uint32_t a, uint32_t b)
{
    simde_float32x4_t rows[4];
    simde_float64x2_t low[4], high[4];
    for (uint32_t i = 0; i < 4; i++)
    {
        const simde_float32x4_t row = LoadGuestVec4(base, b + i * 16);
        low[i] = simde_vcvt_f64_f32(simde_vget_low_f32(row));
        high[i] = simde_vcvt_high_f64_f32(row);
        rows[i] = LoadGuestVec4(base, a + i * 16);
    }

    for (uint32_t i = 0; i < 4; i++)
    {
        const simde_float64x2_t xy = simde_vcvt_f64_f32(simde_vget_low_f32(rows[i]));
        const simde_float64x2_t zw = simde_vcvt_high_f64_f32(rows[i]);
        const auto combine = [&](const simde_float64x2_t* m)
        {
            simde_float64x2_t sum = simde_vmulq_laneq_f64(m[0], xy, 0);
            sum = simde_vfmaq_laneq_f64(sum, m[1], xy, 1);
            sum = simde_vfmaq_laneq_f64(sum, m[2], zw, 0);
            return TruncateToFloat(simde_vfmaq_laneq_f64(sum, m[3], zw, 1));
        };
        StoreGuestVec4(base, result + i * 16, simde_vcvt_high_f32_f64(simde_vcvt_f32_f64(combine(low)), combine(high)));
    }
}

PPC_FUNC(sub_82168C48)
{
    ctx.fpscr.enableFlushMode();
    MultiplyMatrix(base, ctx.r3.u32, ctx.r5.u32, ctx.r4.u32);
}

PPC_FUNC(sub_82272648)
{
    ctx.fpscr.enableFlushMode();
    MultiplyMatrix(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
}

// Bounds (min, max) of 8 points transformed by a matrix, each divided by its w. Same operations as the guest's.
PPC_FUNC(sub_825A1490)
{
    ctx.fpscr.enableFlushMode();

    simde__m128 rows[4];
    for (uint32_t i = 0; i < 4; i++)
        rows[i] = simde__m128(LoadGuestVec4(base, ctx.r4.u32 + i * 16));

    const simde__m128 one = simde_mm_set1_ps(1.0f);
    simde__m128 lower{}, upper{};
    for (uint32_t i = 0; i < 8; i++)
    {
        const simde__m128 point = simde__m128(LoadGuestVec4(base, (ctx.r5.u32 + i * 16) & ~0xF));
        simde__m128 v = simde_mm_vmaddfp(rows[2], simde_mm_shuffle_ps(point, point, 0xAA), rows[3]);
        v = simde_mm_vmaddfp(simde_mm_shuffle_ps(point, point, 0x55), rows[1], v);
        v = simde_mm_vmaddfp(simde_mm_shuffle_ps(point, point, 0x00), rows[0], v);

        const simde__m128 w = simde_mm_shuffle_ps(v, v, 0xFF);
        const simde__m128 estimate = simde_mm_div_ps(one, w);
        simde__m128 inverse = simde_mm_vmaddfp(estimate, simde_mm_vnmsubfp(w, estimate, one), estimate);
        const simde__m128 valid = simde_mm_cmpeq_ps(inverse, inverse);
        inverse = simde_mm_vmaddfp(inverse, simde_mm_vnmsubfp(w, inverse, one), inverse);
        inverse = simde_mm_or_ps(simde_mm_andnot_ps(valid, estimate), simde_mm_and_ps(valid, inverse));
        v = simde_mm_mul_ps(v, inverse);

        lower = i == 0 ? v : simde_mm_vminfp(lower, v);
        upper = i == 0 ? v : simde_mm_vmaxfp(upper, v);
    }

    StoreGuestVec4(base, ctx.r3.u32, simde_float32x4_t(lower));
    StoreGuestVec4(base, ctx.r3.u32 + 16, simde_float32x4_t(upper));
}

// Which side of a plane a box (center, half extent) is on: 0 outside, 1 crossing, 2 inside. The extent's w must be 0.
static inline uint32_t TestPlane(simde_float32x4_t center, simde_float32x4_t extent, simde_float32x4_t plane)
{
    const auto dot = [](simde_float32x4_t a, simde_float32x4_t b)
    {
        const simde_float64x2_t low = simde_vmulq_f64(simde_vcvt_f64_f32(simde_vget_low_f32(a)), simde_vcvt_f64_f32(simde_vget_low_f32(b)));
        return simde_vaddvq_f64(simde_vfmaq_f64(low, simde_vcvt_high_f64_f32(a), simde_vcvt_high_f64_f32(b)));
    };

    const double distance = dot(center, plane);
    const double radius = dot(extent, simde_vabsq_f32(plane));
    return distance > radius ? 0 : distance >= -radius ? 1 : 2;
}

PPC_FUNC(sub_825A0910)
{
    ctx.fpscr.enableFlushMode();
    // Vector registers hold w in lane 0.
    const simde_float32x4_t extent = simde_vsetq_lane_f32(0.0f, simde_vld1q_f32(ctx.v2.f32), 0);
    ctx.r3.u64 = TestPlane(simde_vld1q_f32(ctx.v1.f32), extent, simde_vld1q_f32(ctx.v3.f32));
}

// Box (r4: min, max) against the 6 planes of a frustum (r3): 0 outside, 1 crossing, 2 inside. The visibility job the
// main thread waits for runs this for every object.
PPC_FUNC(sub_825A0968)
{
    ctx.fpscr.enableFlushMode();
    const uint32_t planes = ctx.r3.u32;
    const simde_float32x4_t min = LoadGuestVec4(base, ctx.r4.u32 & ~0xF);
    const simde_float32x4_t max = LoadGuestVec4(base, (ctx.r4.u32 + 16) & ~0xF);
    const simde_float32x4_t center = simde_vsetq_lane_f32(1.0f, simde_vmulq_n_f32(simde_vaddq_f32(max, min), 0.5f), 3);
    const simde_float32x4_t extent = simde_vsetq_lane_f32(0.0f, simde_vmulq_n_f32(simde_vsubq_f32(max, min), 0.5f), 3);

    uint32_t sides = 0;
    for (uint32_t i = 0; i < 6; i++)
    {
        const uint32_t side = TestPlane(center, extent, LoadGuestVec4(base, (planes + i * 16) & ~0xF));
        if (side == 0)
        {
            ctx.r3.u64 = 0;
            return;
        }
        sides |= side;
    }

    ctx.r3.u64 = sides == 2 ? 2 : 1;
}

// Guest uncompress(dst, dstCapacity, src, srcLength) of the archive loader: zlib 1.2 (inflateInit_ / inflate /
// inflateEnd, header and adler32 checked) recompiled, which stalled the main thread for up to 100 ms per file while
// a level streams in. Same contract: 1 when the stream ends inside dst, else 0 (the guest also logs the error).
PPC_FUNC(sub_825BE758)
{
    uLongf length = ctx.r4.u32;
    const int result = uncompress(base + ctx.r3.u32, &length, base + ctx.r5.u32, ctx.r6.u32);
    ctx.r3.u64 = result == Z_OK ? 1 : 0;
}

// Uploads three 4x4 matrices (element [this+4] of the arrays r5, r6, r7) to vertex constants c64-c75, for every draw
// of a scene object. The guest copies them through its stack, 8 bytes at a time, and twice: to the cached and the
// write-combined pointer of BeginShaderConstantF4, which are the same memory here (gpu/guest_device.cpp).
PPC_EXTERN_FUNC(sub_825466E8);
PPC_FUNC(sub_826384D8)
{
    const uint32_t self = ctx.r3.u32;
    const uint32_t offset = PPC_LOAD_U32(self + 4) * 64;
    const uint32_t sources[] = { ctx.r5.u32, ctx.r6.u32, ctx.r7.u32 };

    const uint32_t stack = ctx.r1.u32;
    ctx.r1.u32 = stack - 192;
    ctx.r3.u64 = PPC_LOAD_U32(PPC_LOAD_U32(PPC_LOAD_U32(self + 8) + 4) + 340);
    ctx.r4.u64 = 0;
    ctx.r5.u64 = 64;
    ctx.r6.u64 = ctx.r1.u32 + 80;
    ctx.r7.u64 = ctx.r1.u32 + 84;
    ctx.r8.u64 = 12;
    sub_825466E8(ctx, base);
    const uint32_t constants = PPC_LOAD_U32(ctx.r1.u32 + 80);
    ctx.r1.u32 = stack;

    for (uint32_t i = 0; i < 3; i++)
        memcpy(base + constants + i * 64, base + sources[i] + offset, 64);
}

// Effect manager walks: with a large part of the city in view they were over half of the main thread's time, nearly all
// of it cache misses on linked lists ({ previous, next, object } nodes).

// Marks an effect as finished (flag 4) when no particle emitter of it is alive. The original counts the live emitters
// and only compares the count with zero, so the first live one settles it.
PPC_FUNC(sub_82661AA0)
{
    const uint32_t effect = ctx.r3.u32;
    const uint32_t flags = PPC_LOAD_U32(effect + 8);
    if (flags & (4 | 2))
        return;

    const uint32_t end = effect + 40;
    for (uint32_t node = PPC_LOAD_U32(effect + 44); node != end; node = PPC_LOAD_U32(node + 4))
    {
        if (!(PPC_LOAD_U32(PPC_LOAD_U32(node + 8) + 52) & 0x80000000))
            return;
    }

    PPC_STORE_U32(effect + 8, PPC_LOAD_U32(effect + 8) | 4);
}

// The long lists (scene objects, emitters: thousands of nodes) barely change between frames, but a list alone cannot be
// fetched ahead: the next address is only known once the node has arrived from memory. So the order of the last walk is
// kept, and nodes are fetched a few steps ahead by it. These are only cache hints: the walk itself follows the list.
namespace
{
    std::atomic<uint32_t> g_walkedNodes, g_foretoldNodes; // of the long walks, for the "phases:" line
    std::mutex g_listHistoryMutex;

    struct ListHistory
    {
        static constexpr uint32_t FirstNode = 16; // shorter walks are left alone
        static constexpr size_t Ahead = 8;        // a miss takes about as long as the work on this many nodes

        struct Entry
        {
            uint32_t node, object;
        };

        uint32_t list = 0; // guest address of the list head
        uint32_t lastUse = 0;
        bool busy = false;
        std::vector<Entry> last, current;
        size_t position = 0; // in `last`: the node expected next
        uint32_t foretold = 0;

        void Release()
        {
            g_walkedNodes.fetch_add(uint32_t(current.size()), std::memory_order_relaxed);
            g_foretoldNodes.fetch_add(foretold, std::memory_order_relaxed);
            std::swap(last, current);
            std::lock_guard lock(g_listHistoryMutex);
            busy = false;
        }

        void Visit(const uint8_t* base, uint32_t node, uint32_t object)
        {
            current.push_back({ node, object });

            // Nodes added since the last walk are not found, removed ones are skipped over.
            const size_t end = std::min(last.size(), position + 16);
            for (size_t i = position; i < end; i++)
            {
                if (last[i].node != node)
                    continue;

                position = i + 1;
                foretold++;
                if (i + Ahead < last.size())
                {
                    const Entry& entry = last[i + Ahead];
                    __builtin_prefetch(base + entry.node);
                    __builtin_prefetch(base + entry.object);      // vtable
                    __builtin_prefetch(base + entry.object + 52); // flags
                }
                break;
            }
        }
    };

    // The history of a list, or the least recently used one emptied for it. Null if another walk is using it.
    ListHistory* AcquireListHistory(uint32_t list)
    {
        static ListHistory s_histories[16];
        static uint32_t s_uses;

        std::lock_guard lock(g_listHistoryMutex);
        ListHistory* oldest = nullptr;
        ListHistory* found = nullptr;
        for (auto& history : s_histories)
        {
            if (history.list == list)
                found = &history;
            if (!history.busy && (oldest == nullptr || history.lastUse < oldest->lastUse))
                oldest = &history;
        }

        if (found == nullptr)
        {
            if (oldest == nullptr)
                return nullptr;
            found = oldest;
            found->list = list;
            found->last.clear();
        }
        else if (found->busy)
        {
            return nullptr;
        }

        found->busy = true;
        found->lastUse = ++s_uses;
        found->current.clear();
        found->position = 0;
        found->foretold = 0;
        return found;
    }

    // Calls call(object) for the nodes from `node` to `end`. It may unlink the node it is called for.
    template<typename T>
    inline void WalkList(const uint8_t* base, uint32_t node, uint32_t end, const T& call)
    {
        ListHistory* history = nullptr;
        for (uint32_t count = 0; node != end; count++)
        {
            const uint32_t next = PPC_LOAD_U32(node + 4);
            const uint32_t object = PPC_LOAD_U32(node + 8);
            if (count == ListHistory::FirstNode)
                history = AcquireListHistory(end);
            if (history != nullptr)
                history->Visit(base, node, object);
            call(object);
            node = next;
        }
        if (history != nullptr)
            history->Release();
    }
}

void SwitchTakeWalkStats(uint32_t& walked, uint32_t& foretold)
{
    walked = g_walkedNodes.exchange(0);
    foretold = g_foretoldNodes.exchange(0);
}

// for_each(first r4, end r5, bound member function { r6: function, object; r7: - }), returned through r3.
PPC_FUNC(sub_82585A60)
{
    const uint32_t result = ctx.r3.u32, end = ctx.r5.u32;
    const uint32_t function = ctx.r6.u64 >> 32, object = ctx.r6.u32, extra = ctx.r7.u64 >> 32;
    ctx.r1.u32 -= 128;
    WalkList(base, ctx.r4.u32, end, [&](uint32_t listObject)
    {
        ctx.r3.u64 = object;
        ctx.r4.u64 = listObject;
        PPC_CALL_INDIRECT_FUNC(function);
    });
    ctx.r1.u32 += 128;
    PPC_STORE_U32(result, function);
    PPC_STORE_U32(result + 4, object);
    PPC_STORE_U32(result + 8, extra);
    ctx.r3.u64 = result;
}

// The same with the list object as `this` and two arguments: { r6: function, -; r7: argument 1, argument 2 }.
PPC_FUNC(sub_82594BA8)
{
    const uint32_t result = ctx.r3.u32, end = ctx.r5.u32;
    const uint32_t function = ctx.r6.u64 >> 32, unused = ctx.r6.u32;
    const uint32_t argument1 = ctx.r7.u64 >> 32, argument2 = ctx.r7.u32;
    ctx.r1.u32 -= 144;
    WalkList(base, ctx.r4.u32, end, [&](uint32_t listObject)
    {
        ctx.r3.u64 = listObject;
        ctx.r4.u64 = argument1;
        ctx.r5.u64 = argument2;
        PPC_CALL_INDIRECT_FUNC(function);
    });
    ctx.r1.u32 += 144;
    PPC_STORE_U32(result, function);
    PPC_STORE_U32(result + 4, unused);
    PPC_STORE_U32(result + 8, argument1);
    PPC_STORE_U32(result + 12, argument2);
    ctx.r3.u64 = result;
}

// Havok's MOPP ray cast (hkMoppLongRay...::queryRayOnTree): runs the bytecode of a collision tree against a ray and
// calls the game for every primitive the ray may touch. Native because it was the hottest function of the main thread
// (13% in the city): recompiled, it keeps the ray in guest memory and switches the FPCR between vector and scalar code.
// Same operations in the same order as the original, so the results are bit-identical (except denormals).
PPC_FUNC_IMPL(__imp__sub_828844E8);

namespace
{
    struct MoppQuery // the parts of the guest structure (r4) that the bytecode reads
    {
        float origin[4];
        float extent[5]; // [4]: +32, for the splits on three axes
        float scale;     // +40
        uint32_t key;    // +44
    };

    struct MoppRay
    {
        float point[2][4];
    };

    struct MoppRayCaster
    {
        PPCContext& ctx;
        uint8_t* base;
        uint32_t self; // +16 shape, +20 scale, +28 hit fraction, +32 the fraction the ray was cut at, +44 input

        // *result = from + (to - from) * t, as the guest does it. result may be one of the inputs.
        static void Lerp(float* result, const float* from, const float* to, float t)
        {
            const simde__m128 splat = simde_mm_set1_ps(t);
            const simde__m128 rest = simde_mm_mul_ps(simde_mm_sub_ps(simde_mm_set1_ps(1.0f), splat), simde_mm_loadu_ps(from));
            simde_mm_storeu_ps(result, simde_mm_vmaddfp(splat, simde_mm_loadu_ps(to), rest));
        }

        float Load(uint32_t address) const
        {
            return std::bit_cast<float>(PPC_LOAD_U32(address));
        }

        // A child got a hit nearer than the ray's current end: cuts the ray there. False if there was none.
        bool CutAtHit(const MoppQuery& query, MoppRay& ray)
        {
            const float fraction = Load(self + 28);
            if (!(fraction < Load(self + 32)))
                return false;

            PPC_STORE_U32(self + 32, std::bit_cast<uint32_t>(fraction));
            const uint32_t input = PPC_LOAD_U32(self + 44) & ~0xF;
            float from[4], to[4];
            simde_vst1q_f32(from, LoadGuestVec4(base, input));
            simde_vst1q_f32(to, LoadGuestVec4(base, input + 16));
            Lerp(to, from, to, fraction);
            const simde_float32x4_t local = simde_vsubq_f32(simde_vld1q_f32(to), LoadGuestVec4(base, (PPC_LOAD_U32(self + 16) + 16) & ~0xF));
            simde_vst1q_f32(ray.point[1], simde_vsubq_f32(simde_vmulq_f32(local, simde_vdupq_n_f32(query.scale)), simde_vld1q_f32(query.origin)));
            return true;
        }

        // A primitive: the original does the calls to the game. It only needs the opcode and the key from the query.
        void Leaf(uint32_t code, uint32_t key)
        {
            ctx.r1.u32 -= 96;
            PPC_STORE_U32(ctx.r1.u32 + 32 + 44, key);
            ctx.r3.u64 = self;
            ctx.r4.u64 = ctx.r1.u32 + 32;
            ctx.r5.u64 = code;
            ctx.r6.u64 = 0; // the ray, not read
            __imp__sub_828844E8(ctx, base);
            ctx.r1.u32 += 96;
            ctx.fpscr.disableFlushMode();
        }

        void Run(MoppQuery query, uint32_t code, MoppRay ray)
        {
            while (true)
            {
                const uint8_t* bytes = base + code;
                const uint32_t op = bytes[0], b1 = bytes[1], b2 = bytes[2], b3 = bytes[3];
                const float (&p)[2][4] = ray.point;
                const float* e = query.extent;

                // A split: children below `low` and above `high` along some direction, start/end = the ray along it.
                float start, end, low, high;
                uint32_t axis = 3, next = 4, nearOffset = 0, farOffset = b3;
                const auto split = [&](float s, float t, float lowValue, float highValue, float extent)
                {
                    start = s;
                    end = t;
                    low = lowValue - extent;
                    high = highValue + extent;
                };

                switch (op)
                {
                case 0:
                    return;

                case 1: case 2: case 3: case 4: // move the origin and double the resolution op times
                {
                    const float scale = float(1u << op);
                    const float offset[4] = { float(b1), float(b2), float(b3), 0.0f };
                    const simde_float32x4_t o = simde_vld1q_f32(offset), s = simde_vdupq_n_f32(scale);
                    for (auto& point : ray.point)
                        simde_vst1q_f32(point, simde_vmulq_f32(simde_vsubq_f32(simde_vld1q_f32(point), o), s));
                    simde_vst1q_f32(query.origin, simde_vmulq_f32(simde_vaddq_f32(simde_vld1q_f32(query.origin), o), s));
                    simde_vst1q_f32(query.extent, simde_vmulq_f32(s, simde_vld1q_f32(query.extent)));
                    query.extent[4] *= scale;
                    query.scale *= scale;
                    code += 4;
                    continue;
                }

                case 5: code += b1 + 2; continue;
                case 6: code += (b1 << 8 | b2) + 3; continue;
                case 7: code += (b1 << 16 | b2 << 8 | b3) + 4; continue;

                case 9: query.key += b1; code += 2; continue;
                case 10: query.key += b1 << 8 | b2; code += 3; continue;
                case 11: query.key = b1 << 24 | b2 << 16 | b3 << 8 | bytes[4]; code += 5; continue;

                case 16: case 17: case 18:
                    axis = op - 16;
                    split(p[0][axis], p[1][axis], float(b2), float(b1), e[axis]);
                    break;
                case 19: split(p[0][2] + p[0][1], p[1][2] + p[1][1], float(b2 * 2), float(b1 * 2), (e[2] + e[1]) * 2.0f); break;
                case 20: split(p[0][1] - p[0][2], p[1][1] - p[1][2], float(int(b2 * 2) - 255), float(int(b1 * 2) - 255), (e[2] + e[1]) * 2.0f); break;
                case 21: split(p[0][2] + p[0][0], p[1][2] + p[1][0], float(b2 * 2), float(b1 * 2), (e[2] + e[0]) * 2.0f); break;
                case 22: split(p[0][0] - p[0][2], p[1][0] - p[1][2], float(int(b2 * 2) - 255), float(int(b1 * 2) - 255), (e[2] + e[0]) * 2.0f); break;
                case 23: split(p[0][1] + p[0][0], p[1][1] + p[1][0], float(b2 * 2), float(b1 * 2), (e[1] + e[0]) * 2.0f); break;
                case 24: split(p[0][0] - p[0][1], p[1][0] - p[1][1], float(int(b2 * 2) - 255), float(int(b1 * 2) - 255), (e[1] + e[0]) * 2.0f); break;
                case 25: split((p[0][2] + p[0][1]) + p[0][0], (p[1][2] + p[1][1]) + p[1][0], float(b2 * 3), float(b1 * 3), e[4]); break;
                case 26: split((p[0][1] + p[0][0]) - p[0][2], (p[1][1] + p[1][0]) - p[1][2], float((int(b2) - 85) * 3), float((int(b1) - 85) * 3), e[4]); break;
                case 27: split((p[0][0] - p[0][1]) + p[0][2], (p[1][0] - p[1][1]) + p[1][2], float((int(b2) - 85) * 3), float((int(b1) - 85) * 3), e[4]); break;
                case 28: split((p[0][0] - p[0][1]) - p[0][2], (p[1][0] - p[1][1]) - p[1][2], float((int(b2) - 170) * 3), float((int(b1) - 170) * 3), e[4]); break;

                case 32: case 33: case 34:
                    axis = op - 32;
                    next = 3;
                    farOffset = b2;
                    split(p[0][axis], p[1][axis], float(b1), float(b1) + 1.0f, e[axis]);
                    break;
                case 35: case 36: case 37:
                    axis = op - 35;
                    next = 7;
                    nearOffset = b3 << 8 | bytes[4];
                    farOffset = bytes[5] << 8 | bytes[6];
                    split(p[0][axis], p[1][axis], float(b2), float(b1), e[axis]);
                    break;

                case 38: case 39: case 40: // cut the ray to a slab
                case 41: case 42: case 43: // the same with 24-bit bounds
                {
                    if (op < 41)
                    {
                        axis = op - 38;
                        low = float(b1) - e[axis];
                        high = float(b2) + e[axis];
                        code += 3;
                    }
                    else
                    {
                        axis = op - 41;
                        const float scale = Load(self + 20);
                        const auto bound = [&](uint32_t value)
                        {
                            return float(double(float(value) * scale) * double(query.scale) - double(query.origin[axis]));
                        };
                        low = bound(b1 << 16 | b2 << 8 | b3) - e[axis];
                        high = bound(bytes[4] << 16 | bytes[5] << 8 | bytes[6]) + e[axis];
                        code += 7;
                    }

                    start = p[0][axis];
                    end = p[1][axis];
                    const uint32_t down = !(start < end);
                    if ((down ? start : end) < low || (down ? end : start) > high)
                        return;

                    const MoppRay whole = ray;
                    const float startHigh = start - high, endHigh = end - high;
                    if (endHigh * startHigh < 0.0f)
                        Lerp(ray.point[1 - down], whole.point[0], whole.point[1], startHigh / (startHigh - endHigh));
                    const float startLow = start - low, endLow = end - low;
                    if (endLow * startLow < 0.0f)
                        Lerp(ray.point[down], whole.point[0], whole.point[1], startLow / (startLow - endLow));
                    continue;
                }

                case 48 ... 83:
                    Leaf(code, query.key);
                    return;

                case 96: case 97: case 98: case 99: code += 2; continue; // properties: nothing reads them
                case 100: case 101: case 102: case 103: code += 3; continue;
                case 104: case 105: case 106: case 107: code += 5; continue;

                default: // the original logs "unknown command" and repeats it forever
                    return;
                }

                const uint32_t nearCode = code + next + nearOffset, farCode = code + next + farOffset;
                if (end < low && start < low)
                {
                    code = nearCode;
                    continue;
                }
                if (start > high && end > high)
                {
                    code = farCode;
                    continue;
                }

                // Both children: first the one the ray enters first, each with its part of the ray.
                MoppRay part = ray;
                const float startHigh = start - high, endHigh = end - high, startLow = start - low, endLow = end - low;
                if (startHigh < endHigh)
                {
                    if (endHigh * startHigh < 0.0f)
                        Lerp(part.point[1], ray.point[0], ray.point[1], startHigh / (startHigh - endHigh));
                    Run(query, nearCode, part);
                    if (endLow * startLow < 0.0f)
                        Lerp(ray.point[0], ray.point[0], ray.point[1], startLow / (startLow - endLow));
                    if (CutAtHit(query, ray) && axis < 3 && ray.point[1][axis] < low)
                        return;
                    code = farCode;
                }
                else
                {
                    if (endLow * startLow < 0.0f)
                        Lerp(part.point[1], ray.point[0], ray.point[1], startLow / (startLow - endLow));
                    Run(query, farCode, part);
                    if (endHigh * startHigh < 0.0f)
                        Lerp(ray.point[0], ray.point[0], ray.point[1], startHigh / (startHigh - endHigh));
                    if (CutAtHit(query, ray) && axis < 3 && ray.point[1][axis] > high)
                        return;
                    code = nearCode;
                }
            }
        }
    };
}

// (r3 caster, r4 query, r5 bytecode, r6 ray). The only outside caller drops the ray, so it is not written back.
PPC_FUNC(sub_828844E8)
{
    const uint32_t address = ctx.r4.u32, points = ctx.r6.u32;
    MoppRayCaster caster{ ctx, base, ctx.r3.u32 };
    MoppQuery query;
    simde_vst1q_f32(query.origin, LoadGuestVec4(base, address & ~0xF));
    simde_vst1q_f32(query.extent, LoadGuestVec4(base, (address + 16) & ~0xF));
    query.extent[4] = caster.Load(address + 32);
    query.scale = caster.Load(address + 40);
    query.key = PPC_LOAD_U32(address + 44);
    MoppRay ray;
    simde_vst1q_f32(ray.point[0], LoadGuestVec4(base, points & ~0xF));
    simde_vst1q_f32(ray.point[1], LoadGuestVec4(base, (points + 16) & ~0xF));
    ctx.fpscr.disableFlushMode();
    caster.Run(query, ctx.r5.u32, ray);
}

// Havok's GSK (distance and closest points of two convex shapes) with its hottest leaves: half of the physics step in
// the Wave Ocean loop. Recompiled, every vector goes through the guest context and memory. Same operations in the same
// order as the original, so the results are bit-identical. Vectors here hold x in lane 0.
PPC_EXTERN_FUNC(sub_8287E390); // vertex of a tetrahedron that is not needed, or -1
PPC_EXTERN_FUNC(sub_8287D5D0); // reduces an edge against a triangle
PPC_EXTERN_FUNC(sub_82878100); // closest points of two edges
PPC_EXTERN_FUNC(sub_8287E5B8); // penetration
PPC_FUNC_IMPL(__imp__sub_82ABA848);

namespace
{
    using Vec = simde__m128;

    inline Vec LoadVec(const uint8_t* base, uint32_t address)
    {
        return Vec(LoadGuestVec4(base, address & ~0xF));
    }

    inline void StoreVec(uint8_t* base, uint32_t address, Vec value)
    {
        StoreGuestVec4(base, address, simde_float32x4_t(value));
    }

    inline void CopyVec(uint8_t* base, uint32_t to, uint32_t from)
    {
        memcpy(base + to, base + from, 16);
    }

    inline void SwapVec(uint8_t* base, uint32_t a, uint32_t b)
    {
        const simde_uint8x16_t va = simde_vld1q_u8(base + a), vb = simde_vld1q_u8(base + b);
        simde_vst1q_u8(base + a, vb);
        simde_vst1q_u8(base + b, va);
    }

    inline Vec Yzx(Vec v)
    {
        return simde_mm_shuffle_ps(v, v, SIMDE_MM_SHUFFLE(3, 0, 2, 1));
    }

    inline Vec Cross(Vec a, Vec b)
    {
        return Yzx(simde_mm_sub_ps(simde_mm_mul_ps(a, Yzx(b)), simde_mm_mul_ps(Yzx(a), b)));
    }

    inline Vec Negate(Vec v)
    {
        return simde_mm_xor_ps(v, simde_mm_set1_ps(-0.0f));
    }

    // vmsum3fp: the same sum as simde_mm_vmsumfp<3>, which expects x in lane 3.
    inline float Dot(Vec a, Vec b)
    {
#ifdef PPC_VMX_FAST_DOT
        const simde_float32x4_t fa = simde_float32x4_t(a), fb = simde_float32x4_t(b);
        const simde_float64x2_t xy = simde_vmulq_f64(simde_vcvt_f64_f32(simde_vget_low_f32(fa)), simde_vcvt_f64_f32(simde_vget_low_f32(fb)));
        const simde_float64x2_t z = simde_vsetq_lane_f64(0.0, simde_vmulq_f64(simde_vcvt_high_f64_f32(fa), simde_vcvt_high_f64_f32(fb)), 1);
        const simde_float64x2_t sum = simde_vdupq_n_f64(simde_vaddvq_f64(simde_vaddq_f64(z, xy)));
        return float(simde_vgetq_lane_f64(TruncateToFloat(sum), 0));
#else
        return simde_mm_cvtss_f32(simde_mm_vmsumfp<3>(simde_mm_shuffle_ps(a, a, SIMDE_MM_SHUFFLE(0, 1, 2, 3)), simde_mm_shuffle_ps(b, b, SIMDE_MM_SHUFFLE(0, 1, 2, 3))));
#endif
    }

    struct Vec3x3 // three vectors by component: x of all three, y, z; lane 3 is unused
    {
        Vec x, y, z;
    };

    inline Vec3x3 Transpose(Vec a, Vec b, Vec c)
    {
        const Vec zero = simde_mm_setzero_ps();
        const Vec acLow = simde_mm_unpacklo_ps(a, c), acHigh = simde_mm_unpackhi_ps(a, c);
        const Vec bLow = simde_mm_unpacklo_ps(b, zero), bHigh = simde_mm_unpackhi_ps(b, zero);
        return { simde_mm_unpacklo_ps(acLow, bLow), simde_mm_unpackhi_ps(acLow, bLow), simde_mm_unpacklo_ps(acHigh, bHigh) };
    }

    // (Dot(row 0, v), Dot(row 1, v), Dot(row 2, v), 0)
    inline Vec Dots(const Vec3x3& rows, Vec v)
    {
#ifdef PPC_VMX_FAST_DOT
        const simde_float32x4_t x = simde_float32x4_t(rows.x), y = simde_float32x4_t(rows.y), z = simde_float32x4_t(rows.z);
        const simde_float64x2_t xy = simde_vcvt_f64_f32(simde_vget_low_f32(simde_float32x4_t(v)));
        const simde_float64x2_t zw = simde_vcvt_high_f64_f32(simde_float32x4_t(v));
        const auto sum = [&](simde_float64x2_t dx, simde_float64x2_t dy, simde_float64x2_t dz)
        {
            const simde_float64x2_t zx = simde_vfmaq_laneq_f64(simde_vmulq_laneq_f64(dz, zw, 0), dx, xy, 0);
            return TruncateToFloat(simde_vaddq_f64(simde_vfmaq_laneq_f64(simde_vdupq_n_f64(0.0), dy, xy, 1), zx));
        };
        const simde_float64x2_t low = sum(simde_vcvt_f64_f32(simde_vget_low_f32(x)), simde_vcvt_f64_f32(simde_vget_low_f32(y)), simde_vcvt_f64_f32(simde_vget_low_f32(z)));
        const simde_float64x2_t high = sum(simde_vcvt_high_f64_f32(x), simde_vcvt_high_f64_f32(y), simde_vcvt_high_f64_f32(z));
        return Vec(simde_vsetq_lane_f32(0.0f, simde_vcvt_high_f32_f64(simde_vcvt_f32_f64(low), high), 3));
#else
        const Vec zero = simde_mm_setzero_ps();
        const Vec low = simde_mm_unpacklo_ps(rows.x, rows.y), high = simde_mm_unpacklo_ps(rows.z, zero), last = simde_mm_unpackhi_ps(rows.x, rows.y);
        return simde_mm_setr_ps(Dot(simde_mm_movelh_ps(low, high), v), Dot(simde_mm_movehl_ps(high, low), v),
            Dot(simde_mm_shuffle_ps(last, simde_mm_unpackhi_ps(rows.z, zero), SIMDE_MM_SHUFFLE(1, 0, 1, 0)), v), 0.0f);
#endif
    }

    inline Vec TransformPoint(const Vec (&rows)[4], Vec point)
    {
        Vec v = simde_mm_mul_ps(rows[0], simde_mm_shuffle_ps(point, point, 0x00));
        v = simde_mm_vmaddfp(rows[1], simde_mm_shuffle_ps(point, point, 0x55), v);
        v = simde_mm_vmaddfp(rows[2], simde_mm_shuffle_ps(point, point, 0xAA), v);
        return simde_mm_add_ps(v, rows[3]);
    }

    // The state (r3): sizes of the simplices of A and B at +0 and +4, their limits at +8 and +12, +16 no penetration
    // wanted, +20 changed, points of A at +32, of B in A's space at +160 and in its own at +224, +288 separating
    // vector, +304 closest points of two edges, +352 barycentric coordinates, +368 side to leave alone, +372 last size of B.
    struct Gsk
    {
        PPCContext& ctx;
        uint8_t* base;
        uint32_t state;

        static constexpr uint32_t A = 32, B = 160, LocalB = 224, Normal = 288;

        Vec Load(uint32_t offset) const { return LoadVec(base, state + offset); }
        void Store(uint32_t offset, Vec value) const { StoreVec(base, state + offset, value); }
        void Copy(uint32_t to, uint32_t from) const { CopyVec(base, state + to, state + from); }
        int32_t Size(uint32_t side) const { return PPC_LOAD_U32(state + side * 4); }
        void SetSize(uint32_t side, int32_t size) const { PPC_STORE_U32(state + side * 4, size); }

        // Which edges of the triangle at `triangle` the point is outside of: 8, 4, 2 (14: it is above or below).
        // For a nonzero side stores the triangle's normal, turned towards A when the point is inside.
        uint32_t TriangleRegion(Vec point, uint32_t triangle, int32_t side) const
        {
            const Vec p0 = LoadVec(base, triangle), p1 = LoadVec(base, triangle + 16), p2 = LoadVec(base, triangle + 32);
            const Vec normal = Cross(simde_mm_sub_ps(p2, p1), simde_mm_sub_ps(p0, p2));

            // Edge i goes from corner (1, 2, 0)[i] to the next one.
            const Vec3x3 corner = Transpose(p1, p2, p0);
            const Vec ex = simde_mm_sub_ps(Yzx(corner.x), corner.x), px = simde_mm_sub_ps(simde_mm_shuffle_ps(point, point, 0x00), corner.x);
            const Vec ey = simde_mm_sub_ps(Yzx(corner.y), corner.y), py = simde_mm_sub_ps(simde_mm_shuffle_ps(point, point, 0x55), corner.y);
            const Vec ez = simde_mm_sub_ps(Yzx(corner.z), corner.z), pz = simde_mm_sub_ps(simde_mm_shuffle_ps(point, point, 0xAA), corner.z);
            const Vec weights = Dots({
                simde_mm_sub_ps(simde_mm_mul_ps(py, ez), simde_mm_mul_ps(pz, ey)),
                simde_mm_sub_ps(simde_mm_mul_ps(pz, ex), simde_mm_mul_ps(px, ez)),
                simde_mm_sub_ps(simde_mm_mul_ps(px, ey), simde_mm_mul_ps(py, ex)) }, normal);
            Store(352, weights);

            const simde_uint32x4_t signs = simde_vshrq_n_u32(simde_vreinterpretq_u32_f32(simde_float32x4_t(weights)), 31);
            const uint32_t order[] = { 8, 4, 2, 0 };
            const uint32_t region = simde_vaddvq_u32(simde_vmulq_u32(signs, simde_vld1q_u32(order)));
            if (side == 0)
                return region;

            Store(Normal, normal);
            if (region == 14 && Dot(normal, simde_mm_sub_ps(Load(A), Load(B))) < 0.0f)
            {
                Store(Normal, Negate(normal));
                SwapVec(base, triangle, triangle + 16);
                SwapVec(base, triangle + 64, triangle + 80);
                const uint32_t first = PPC_LOAD_U32(state + 352);
                PPC_STORE_U32(state + 352, PPC_LOAD_U32(state + 356));
                PPC_STORE_U32(state + 356, first);
                PPC_STORE_U32(state + 20, 1);
            }
            return region;
        }

        void CallOriginal(void (*function)(PPCContext& __restrict, uint8_t*), uint32_t r3, uint32_t r4)
        {
            ctx.r3.u64 = r3;
            ctx.r4.u64 = r4;
            function(ctx, base);
        }

        // The simplex of one side is a tetrahedron: drops a vertex. False when the other side's point is inside.
        bool ReduceTetrahedron(uint32_t side)
        {
            const uint32_t points = side ? B : A;
            ctx.f1.f64 = side ? 1.0 : -1.0;
            CallOriginal(sub_8287E390, state + (side ? A : B), state + points);
            const int32_t vertex = ctx.r3.s32;
            if (vertex < 0)
                return false;
            SetSize(side, Size(side) - 1);
            Copy(points + vertex * 16, points + 48);
            if (side)
                Copy(LocalB + vertex * 16, LocalB + 48);
            return true;
        }

        void CopyPoint(uint32_t side, uint32_t to, uint32_t from) const
        {
            const uint32_t points = side ? B : A;
            Copy(points + to * 16, points + from * 16);
            if (side)
                Copy(LocalB + to * 16, LocalB + from * 16);
        }

        enum class Step { Again, Edge, Done };

        // A point against the triangle of `side`.
        Step PointTriangle(uint32_t side)
        {
            // By region / 2: the corner the point is closest to, or the edge to keep - 8, or -1 (on an edge or above).
            static constexpr int8_t c_region[] = { -1, 2, 1, -8, 0, -7, -6, -1 };
            const uint32_t points = side ? B : A;
            const Vec point = Load(side ? A : B);
            const uint32_t region = TriangleRegion(point, state + points, side ? 8 : -8);
            if (region == 14)
                return Step::Done;

            int32_t corner = c_region[region / 2];
            if (corner < 0)
            {
                corner += 8;
                if (corner > 3)
                    corner = 1;
                SetSize(side, Size(side) - 1);
                CopyPoint(side, corner, 2);
                return Step::Edge;
            }

            const uint32_t previous = (corner + 2) % 3, next = (corner + 1) % 3;
            const Vec from = Load(points + corner * 16), local = simde_mm_sub_ps(point, from);
            const float toPrevious = Dot(local, simde_mm_sub_ps(Load(points + previous * 16), from));
            const float toNext = Dot(local, simde_mm_sub_ps(Load(points + next * 16), from));
            SetSize(side, 2);
            if (!(toPrevious < 0.0f))
            {
                CopyPoint(side, next, 2);
                return Step::Again;
            }
            CopyPoint(side, previous, 2);
            if (toNext < 0.0f)
            {
                SetSize(side, 1);
                CopyPoint(side, next == 2 ? previous : next, 1);
            }
            return Step::Again;
        }

        // A point against the edge of `side`: the separating vector from the edge (or its end) to the point.
        void PointEdge(uint32_t side)
        {
            const uint32_t points = side ? B : A;
            const Vec point = Load(side ? A : B), start = Load(points), end = Load(points + 16);
            const Vec fromStart = simde_mm_sub_ps(start, point), edge = simde_mm_sub_ps(end, start), fromEnd = simde_mm_sub_ps(end, point);
            const bool endBehind = Dot(fromEnd, edge) < 0.0f, startBehind = Dot(fromStart, edge) < 0.0f;
            if (endBehind != startBehind)
            {
                const Vec across = Cross(fromEnd, fromStart);
                Store(Normal, side ? Cross(edge, across) : Cross(across, edge));
                return;
            }
            if (endBehind)
            {
                Copy(points, points + 16);
                Copy(points + 64, points + 80);
            }
            SetSize(side, Size(side) - 1);
            Store(Normal, simde_mm_sub_ps(Load(A), Load(B)));
        }

        Step EdgeEdge()
        {
            const Vec edgeA = simde_mm_sub_ps(Load(A + 16), Load(A)), edgeB = simde_mm_sub_ps(Load(B + 16), Load(B));
            const uint32_t stackA = ctx.r1.u32 + 240, stackB = ctx.r1.u32 + 224;
            StoreVec(base, stackA, edgeA);
            StoreVec(base, stackB, edgeB);
            ctx.r5.u64 = state + B;
            ctx.r6.u64 = stackB;
            ctx.r7.u64 = state + 304;
            CallOriginal(sub_82878100, state + A, stackA);
            const uint32_t ends = ctx.r3.u32; // 1: end of A, 2: start of A, 4: end of B, 8: start of B
            if (ends == 0)
            {
                const Vec normal = Cross(edgeA, edgeB);
                const bool away = Dot(normal, simde_mm_sub_ps(Load(A), Load(B))) < 0.0f;
                Store(Normal, away ? Negate(normal) : normal);
                return Step::Done;
            }
            if (ends & 1)
                CopyPoint(0, 0, 1);
            if (ends & 3)
                SetSize(0, 1);
            if (ends & 4)
                CopyPoint(1, 0, 1);
            if (ends & 12)
                SetSize(1, 1);
            return Step::Again;
        }

        // Drops the points that do not take part in the closest features and stores the separating vector.
        // False when it gives up: the shapes overlap.
        bool ReduceSimplex()
        {
            while (true)
            {
                bool done = true;
                switch (Size(0) << 3 | Size(1))
                {
                case 1 << 3 | 1:
                    Store(Normal, simde_mm_sub_ps(Load(A), Load(B)));
                    break;
                case 1 << 3 | 2:
                    PointEdge(1);
                    break;
                case 2 << 3 | 1:
                    PointEdge(0);
                    break;
                case 1 << 3 | 4:
                case 4 << 3 | 1:
                    if (!ReduceTetrahedron(Size(1) == 4))
                        return false;
                    [[fallthrough]];
                case 1 << 3 | 3:
                case 3 << 3 | 1:
                {
                    const uint32_t side = Size(1) == 3;
                    const Step step = PointTriangle(side);
                    if (step == Step::Edge)
                        PointEdge(side);
                    done = step != Step::Again;
                    break;
                }
                case 2 << 3 | 3:
                case 3 << 3 | 2:
                {
                    const uint32_t side = Size(1) == 3; // of the triangle
                    ctx.r5.u64 = state + (side ? B : A);
                    ctx.r6.u64 = state + (side ? 0 : 4);
                    ctx.r7.u64 = state + (side ? 4 : 0);
                    ctx.r8.u64 = PPC_LOAD_U32(state + 372) == 2;
                    ctx.r9.s64 = side ? 8 : -8;
                    CallOriginal(sub_8287D5D0, state, state + (side ? A : B));
                    if (ctx.r3.u32 == 1)
                        return false;
                    if (ctx.r3.u32 != 2)
                        break;
                    [[fallthrough]];
                }
                case 2 << 3 | 2:
                    done = EdgeEdge() == Step::Done;
                    break;
                default:
                    return false;
                }

                if (done)
                {
                    PPC_STORE_U32(state + 372, Size(1));
                    return true;
                }
            }
        }

        // Asks the shape for its furthest point along `direction` and adds it to the simplex of `side`, unless that
        // gains nothing over the points that are there.
        bool AddSupport(uint32_t side, uint32_t shape, Vec direction, uint32_t stack, float limit)
        {
            const uint32_t points = side ? LocalB : A;
            StoreVec(base, stack, direction);
            ctx.r3.u64 = shape;
            ctx.r4.u64 = stack;
            ctx.r5.u64 = state + points + Size(side) * 16;
            PPC_CALL_INDIRECT_FUNC(PPC_LOAD_U32(PPC_LOAD_U32(shape) + 36));

            const int32_t size = Size(side);
            const Vec point = Load(points + size * 16);
            direction = LoadVec(base, stack);
            const auto gain = [&](uint32_t i)
            {
                const float distance = Dot(simde_mm_sub_ps(point, Load(points + i * 16)), direction);
                return distance * std::fabs(distance);
            };
            if (!(gain(0) > limit) || (size == 3 && gain(2) < limit) || ((size == 2 || size == 3) && gain(1) < limit))
                return false;
            return true;
        }

        uint32_t Run(uint32_t shapeA, uint32_t shapeB, uint32_t transform, uint32_t result)
        {
            Vec rows[4];
            for (uint32_t i = 0; i < 4; i++)
                rows[i] = LoadVec(base, transform + i * 16);
            const Vec3x3 inverse = Transpose(rows[0], rows[1], rows[2]);
            for (int32_t i = 0; i < Size(1); i++)
                Store(B + i * 16, TransformPoint(rows, Load(LocalB + i * 16)));

            float epsilon = std::bit_cast<float>(0x2EDBE6FFu);
            for (uint32_t iteration = 1;; iteration++)
            {
                epsilon *= 2.0f;
                const int32_t before = Size(0) + Size(1);
                PPC_STORE_U32(state + 368, 0);

                const bool separated = ReduceSimplex();
                const Vec normal = Load(Normal);
                const float lengthSquared = Dot(normal, normal);
                const float distance = Dot(simde_mm_sub_ps(Load(A), Load(B)), normal);
                PPC_STORE_U32(state + 20, PPC_LOAD_U32(state + 20) | (Size(0) - before + Size(1)));

                const float limit = lengthSquared * epsilon;
                if (!separated || !(distance * std::fabs(distance) > limit) || lengthSquared < epsilon)
                {
                    if (PPC_LOAD_U8(state + 16) != 0)
                    {
                        if (Size(0) + Size(1) > 4)
                        {
                            const bool keepB = Size(0) <= Size(1);
                            SetSize(0, keepB ? 1 : 3);
                            SetSize(1, keepB ? 3 : 1);
                        }
                        return 4;
                    }
                    ctx.r5.u64 = shapeB;
                    ctx.r6.u64 = transform;
                    CallOriginal(sub_8287E5B8, state, shapeA);
                    break;
                }

                // A new support point, first from A in odd iterations and from B in even ones.
                const auto addA = [&]
                {
                    if (Size(0) == Size(2) || PPC_LOAD_U32(state + 368) == 8 ||
                        !AddSupport(0, shapeA, Negate(Load(Normal)), ctx.r1.u32 + 192, limit))
                        return false;
                    SetSize(0, Size(0) + 1);
                    return true;
                };
                const auto addB = [&]
                {
                    if (Size(1) == Size(3) || PPC_LOAD_U32(state + 368) == uint32_t(-8) ||
                        !AddSupport(1, shapeB, Dots(inverse, Load(Normal)), ctx.r1.u32 + 208, limit))
                        return false;
                    Store(B + Size(1) * 16, TransformPoint(rows, Load(LocalB + Size(1) * 16)));
                    SetSize(1, Size(1) + 1);
                    return true;
                };
                if (!(iteration & 1 ? addA() || addB() : addB() || addA()))
                    break;
                PPC_STORE_U32(state + 20, 1);
            }

            // The unit separating vector and the distance along it.
            const Vec between = simde_mm_sub_ps(Load(A), Load(B));
            Vec normal = Load(Normal);
            normal = simde_mm_mul_ps(normal, simde_mm_set1_ps(1.0f / std::sqrt(Dot(normal, normal))));
            Store(Normal, normal);
            StoreVec(base, result, normal);
            const uint32_t distance = std::bit_cast<uint32_t>(Dot(between, normal));
            PPC_STORE_U32(result + 12, distance);
            PPC_STORE_U32(state + 300, distance);
            return 0;
        }
    };
}

// (r3 state, r4 shape A, r5 shape B, r6 transform from B to A, r7 result): 0 separated, 4 overlapping.
PPC_FUNC(sub_8287E970)
{
    ctx.r1.u32 -= 464;
    Gsk gsk{ ctx, base, ctx.r3.u32 };
    const uint32_t result = gsk.Run(ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32);
    ctx.r1.u32 += 464;
    ctx.r3.u64 = result;
}

PPC_FUNC(sub_8287D378)
{
    ctx.r3.u64 = Gsk{ ctx, base, ctx.r3.u32 }.TriangleRegion(LoadVec(base, ctx.r4.u32), ctx.r5.u32, ctx.r6.s32);
}

// *r3 = the transform from the space of *r5 to that of *r4.
PPC_FUNC(sub_8282CC60)
{
    const uint32_t result = ctx.r3.u32, a = ctx.r4.u32, b = ctx.r5.u32;
    const Vec3x3 inverse = Transpose(LoadVec(base, a), LoadVec(base, a + 16), LoadVec(base, a + 32));
    const Vec translation = simde_mm_sub_ps(LoadVec(base, b + 48), LoadVec(base, a + 48));
    for (uint32_t i = 0; i < 3; i++)
        StoreVec(base, result + i * 16, Dots(inverse, LoadVec(base, b + i * 16)));
    StoreVec(base, result + 48, Dots(inverse, translation));
}

// Furthest vertex of a triangle (r3) along *r4, with its offset in w.
PPC_FUNC(sub_82ABDA58)
{
    const uint32_t points = ctx.r3.u32 + 16;
    const Vec dots = Dots(Transpose(LoadVec(base, points), LoadVec(base, points + 16), LoadVec(base, points + 32)), LoadVec(base, ctx.r4.u32));
    float d[4];
    simde_mm_storeu_ps(d, dots);
    uint32_t offset = d[2] > d[1] ? 32 : 16;
    if (d[0] > d[offset / 16])
        offset = 0;
    CopyVec(base, ctx.r5.u32 & ~0xF, (points + offset) & ~0xF);
    PPC_STORE_U32(ctx.r5.u32 + 12, offset | 0x3F000000);
}

// Furthest vertex of a convex hull along *r4, with its index in w. The vertices come in blocks of 4 x, 4 y, 4 z.
PPC_FUNC(sub_82ABA848)
{
    const uint32_t blocks = PPC_LOAD_U32(ctx.r3.u32 + 48);
    const int32_t count = PPC_LOAD_U32(ctx.r3.u32 + 52);
    const auto component = [&](uint32_t i) { return simde_vdupq_n_f32(std::bit_cast<float>(PPC_LOAD_U32(ctx.r4.u32 + i * 4))); };
    const simde_float32x4_t x = component(0), y = component(1), z = component(2);

    simde_float32x4_t best = simde_vdupq_n_f32(std::bit_cast<float>(0xFF7FFFEEu));
    uint32_t index = 0;
    for (int32_t i = 0; i < count; i++)
    {
        const uint32_t block = blocks + i * 48;
        simde_float32x4_t dots = simde_vaddq_f32(simde_vmulq_f32(LoadGuestVec4(base, block & ~0xF), x), simde_vmulq_f32(LoadGuestVec4(base, (block + 16) & ~0xF), y));
        dots = simde_vaddq_f32(dots, simde_vmulq_f32(LoadGuestVec4(base, (block + 32) & ~0xF), z));
        if (simde_vminvq_u32(simde_vcgeq_f32(best, dots)) != 0)
            continue;

        // The largest of the four, the last one of equals.
        best = simde_vdupq_n_f32(simde_vmaxvq_f32(dots));
        const uint64_t equal = simde_vget_lane_u64(simde_vreinterpret_u64_u16(simde_vmovn_u32(simde_vceqq_f32(dots, best))), 0);
        if (equal == 0) // NaN
        {
            __imp__sub_82ABA848(ctx, base);
            return;
        }
        index = i * 4 + (63 - std::countl_zero(equal)) / 16;
    }

    const uint32_t vertex = blocks + (index >> 2) * 48 + (index & 3) * 4;
    for (uint32_t i = 0; i < 3; i++)
        PPC_STORE_U32(ctx.r5.u32 + i * 4, PPC_LOAD_U32(vertex + i * 16));
    PPC_STORE_U32(ctx.r5.u32 + 12, index | 0x3F000000);
}

// Havok: moves one body by a step. The recompiled one passes every scalar through the stack; same operations here.
// r3 body: +16 rotation (3 rows) and +64 position of its origin, +80 and +96 center of mass before and after the step
// (w: time and 1/step), +112 and +128 rotation before and after, +144 center in the body's space, +160 rotation of this
// step (w: angle), +180 and +184 speed limits, +200 and +204 damping, +208 and +224 linear and angular velocity.
// r4: +0 time, +8 step, +12 1/step. r5: velocity to add (gravity).
PPC_FUNC(sub_82848100)
{
    ctx.fpscr.enableFlushMode();
    const uint32_t body = ctx.r3.u32, info = ctx.r4.u32;
    const auto load = [&](uint32_t address) { return std::bit_cast<float>(PPC_LOAD_U32(address)); };
    const auto splat = [](float value) { return simde_mm_set1_ps(value); };
    // fmadds and its kind: one rounding.
    const auto negativeMulSub = [](double a, double b, double c) { return float(-(a * b - c)); };

    const float step = load(info + 8);
    const auto damp = [&](uint32_t offset)
    {
        const float factor = negativeMulSub(load(body + offset), step, 1.0);
        return -factor >= 0.0f ? 0.0f : factor;
    };

    Vec linear = simde_mm_add_ps(LoadVec(base, body + 208), LoadVec(base, ctx.r5.u32 & ~0xF));
    linear = simde_mm_mul_ps(linear, splat(damp(200)));
    Vec angular = simde_mm_mul_ps(LoadVec(base, body + 224), splat(damp(204)));

    const float maxLinear = load(body + 180), linearSquared = Dot(linear, linear);
    if (linearSquared > maxLinear * maxLinear)
        linear = simde_mm_mul_ps(linear, splat(1.0f / std::sqrt(linearSquared) * maxLinear));
    StoreVec(base, body + 208, linear);

    const Vec center = simde_mm_vmaddfp(linear, splat(step), LoadVec(base, body + 96));
    CopyVec(base, body + 80, body + 96);
    PPC_STORE_U32(body + 92, PPC_LOAD_U32(info));
    StoreVec(base, body + 96, center);
    PPC_STORE_U32(body + 108, PPC_LOAD_U32(info + 12));

    const Vec before = LoadVec(base, body + 128);
    CopyVec(base, body + 112, body + 128);

    // The turn: half the angle along the axis, its cosine and sine from polynomials.
    Vec turn = simde_mm_mul_ps(angular, splat(step * 0.5f));
    float angle = Dot(turn, turn) * std::bit_cast<float>(0x3ECF817Au); // (2 / pi)^2
    float maxAngle = load(body + 184) * step;
    if (!(0.9f - maxAngle >= 0.0f))
        maxAngle = 0.9f;
    if (angle > maxAngle * maxAngle)
    {
        const float scale = 1.0f / std::sqrt(angle) * maxAngle;
        angular = simde_mm_mul_ps(angular, splat(scale));
        turn = simde_mm_mul_ps(turn, splat(scale));
        angle = maxAngle * maxAngle;
    }
    StoreVec(base, body + 224, angular);

    const float square = angle * angle;
    float cosine = negativeMulSub(angle, std::bit_cast<float>(0x3F52ACB8u), 1.0);
    cosine = negativeMulSub(square, std::bit_cast<float>(0x3E05A965u), cosine);
    cosine = negativeMulSub(square * angle, std::bit_cast<float>(0x3D35E52Au), cosine);

    StoreVec(base, body + 160, simde_mm_add_ps(turn, turn));
    PPC_STORE_U32(body + 172, std::bit_cast<uint32_t>(std::sqrt(angle) * std::bit_cast<float>(0x40490FDBu))); // pi

    // The quaternion product turn * before.
    const Vec zxyTurn = Yzx(Yzx(turn)), zxyBefore = Yzx(Yzx(before));
    Vec after = simde_mm_sub_ps(simde_mm_mul_ps(Yzx(turn), zxyBefore), simde_mm_mul_ps(zxyTurn, Yzx(before)));
    const float beforeW = load(body + 124);
    after = simde_mm_vmaddfp(before, splat(cosine), after);
    after = simde_mm_vmaddfp(turn, splat(beforeW), after);
    const float w = float(double(beforeW) * cosine - Dot(turn, before));
    after = Vec(simde_vsetq_lane_f32(w, simde_float32x4_t(after), 3));

#ifdef PPC_VMX_FAST_DOT
    const simde_float64x2_t xy = simde_vcvt_f64_f32(simde_vget_low_f32(simde_float32x4_t(after))), zw = simde_vcvt_high_f64_f32(simde_float32x4_t(after));
    const simde_float64x2_t sum = simde_vdupq_n_f64(simde_vaddvq_f64(simde_vfmaq_f64(simde_vmulq_f64(xy, xy), zw, zw)));
    const float lengthSquared = float(simde_vgetq_lane_f64(TruncateToFloat(sum), 0));
#else
    const Vec reversed = simde_mm_shuffle_ps(after, after, SIMDE_MM_SHUFFLE(0, 1, 2, 3));
    const float lengthSquared = simde_mm_cvtss_f32(simde_mm_vmsumfp<4>(reversed, reversed));
#endif
    after = simde_mm_mul_ps(after, splat(1.0f / std::sqrt(lengthSquared)));
    StoreVec(base, body + 128, after);

    // sub_82AAFBE8: the rotation matrix of the quaternion.
    float q[4];
    simde_mm_storeu_ps(q, after);
    const float x2 = q[0] * 2.0f, y2 = q[1] * 2.0f, z2 = q[2] * 2.0f;
    const float xx = q[0] * x2, yy = q[1] * y2, zz = q[2] * z2, xy2 = q[0] * y2, xz = q[0] * z2, yz = q[1] * z2;
    const float wx = q[3] * x2, wy = q[3] * y2, wz = q[3] * z2;
    const Vec row0 = simde_mm_setr_ps(1.0f - (zz + yy), wz + xy2, xz - wy, 0.0f);
    const Vec row1 = simde_mm_setr_ps(xy2 - wz, 1.0f - (zz + xx), wx + yz, 0.0f);
    const Vec row2 = simde_mm_setr_ps(wy + xz, yz - wx, 1.0f - (yy + xx), 0.0f);
    StoreVec(base, body + 16, row0);
    StoreVec(base, body + 32, row1);
    StoreVec(base, body + 48, row2);

    const Vec local = LoadVec(base, body + 144);
    Vec offset = simde_mm_mul_ps(row0, simde_mm_shuffle_ps(local, local, 0x00));
    offset = simde_mm_vmaddfp(row1, simde_mm_shuffle_ps(local, local, 0x55), offset);
    offset = simde_mm_vmaddfp(row2, simde_mm_shuffle_ps(local, local, 0xAA), offset);
    StoreVec(base, body + 64, simde_mm_sub_ps(LoadVec(base, body + 96), offset));
}

// Havok's MOPP box query: runs the bytecode of a collision tree against a box and collects the keys of the primitives
// it may touch. 8.5% of the physics step on the Wave Ocean bridge. Integers only, same visiting order as the original.
PPC_FUNC_IMPL(__imp__sub_82ABE640);
PPC_EXTERN_FUNC(sub_82ABDE48); // adds a key to the results

namespace
{
    struct MoppBoxQuery
    {
        PPCContext& ctx;
        uint8_t* base;
        uint32_t self; // +0 results (data, count, capacity), +16 box end, +32 box start, both 16.16 on three axes

        struct State // the guest's r4: the box in the units of the current part of the tree
        {
            int32_t end[3], start[3];
            uint32_t offset[3];
            uint32_t key, shift;
        };

        static int32_t ShiftRight(int32_t value, uint32_t count) // PowerPC sraw
        {
            return value >> (count & 0x20 ? 31 : count & 0x1F);
        }

        void Leaf(uint32_t key)
        {
            const uint32_t results = PPC_LOAD_U32(self), count = PPC_LOAD_U32(results + 4);
            if (count == (PPC_LOAD_U32(results + 8) & 0x3FFFFFFF))
            {
                ctx.r3.u64 = self;
                ctx.r4.u64 = key;
                sub_82ABDE48(ctx, base); // makes room first
                return;
            }
            PPC_STORE_U32(PPC_LOAD_U32(results) + count * 4, key);
            PPC_STORE_U32(results + 4, count + 1);
        }

        void Run(State q, uint32_t code)
        {
            while (true)
            {
                const uint8_t* bytes = base + code;
                const uint32_t op = bytes[0], b1 = bytes[1], b2 = bytes[2], b3 = bytes[3];
                const int32_t (&e)[3] = q.end, (&s)[3] = q.start;

                // A split: the first child ends at `high`, the second starts at `low` along some direction.
                int32_t end, start, low, high;
                uint32_t next = 4, nearOffset = 0, farOffset = b3;

                switch (op)
                {
                case 0:
                    return;

                case 1: case 2: case 3: case 4: // move the origin and double the resolution op times
                {
                    const uint32_t bits = 16 - (q.shift += op);
                    for (uint32_t i = 0; i < 3; i++)
                    {
                        q.offset[i] = (q.offset[i] + bytes[1 + i]) << op;
                        q.start[i] = ShiftRight(PPC_LOAD_U32(self + 32 + i * 4), bits) - q.offset[i];
                        q.end[i] = ShiftRight(PPC_LOAD_U32(self + 16 + i * 4), bits) + 1 - q.offset[i];
                    }
                    code += 4;
                    continue;
                }

                case 5: code += b1 + 2; continue;
                case 6: code += (b1 << 8 | b2) + 3; continue;
                case 7: code += (b1 << 16 | b2 << 8 | b3) + 4; continue;

                case 9: q.key += b1; code += 2; continue;
                case 10: q.key += b1 << 8 | b2; code += 3; continue;
                case 11: q.key = b1 << 24 | b2 << 16 | b3 << 8 | bytes[4]; code += 5; continue;

                case 16: case 17: case 18: end = e[op - 16]; start = s[op - 16]; low = b2; high = b1; break;
                case 19: end = e[2] + e[1]; start = s[2] + s[1]; low = b2 * 2; high = b1 * 2; break;
                case 20: end = e[1] - s[2]; start = s[1] - e[2]; low = b2 * 2 - 255; high = b1 * 2 - 255; break;
                case 21: end = e[2] + e[0]; start = s[2] + s[0]; low = b2 * 2; high = b1 * 2; break;
                case 22: end = e[0] - s[2]; start = s[0] - e[2]; low = b2 * 2 - 255; high = b1 * 2 - 255; break;
                case 23: end = e[1] + e[0]; start = s[1] + s[0]; low = b2 * 2; high = b1 * 2; break;
                case 24: end = e[0] - s[1]; start = s[0] - e[1]; low = b2 * 2 - 255; high = b1 * 2 - 255; break;
                case 25: end = e[2] + e[1] + e[0]; start = s[2] + s[1] + s[0]; low = b2 * 3; high = b1 * 3; break;
                case 26: end = e[1] - s[2] + e[0]; start = s[1] - e[2] + s[0]; low = (b2 - 85) * 3; high = (b1 - 85) * 3; break;
                case 27: end = e[2] - s[1] + e[0]; start = s[2] - e[1] + s[0]; low = (b2 - 85) * 3; high = (b1 - 85) * 3; break;
                case 28: end = e[0] - s[2] - s[1]; start = s[0] - e[2] - e[1]; low = (b2 - 170) * 3; high = (b1 - 170) * 3; break;

                case 32: case 33: case 34: // the first child is tried even if the box starts after it
                    code += 3;
                    if (e[op - 32] <= int32_t(b1))
                        continue;
                    if (s[op - 32] <= int32_t(b1))
                        Run(q, code);
                    code += b2;
                    continue;

                case 35: case 36: case 37:
                    next = 7;
                    nearOffset = b3 << 8 | bytes[4];
                    farOffset = bytes[5] << 8 | bytes[6];
                    end = e[op - 35]; start = s[op - 35]; low = b2; high = b1;
                    break;

                case 38: case 39: case 40: // nothing below or above a slab
                    if (e[op - 38] < int32_t(b1) || s[op - 38] >= int32_t(b2))
                        return;
                    code += 3;
                    continue;

                case 41: case 42: case 43: // the same with 24-bit bounds
                    if (int32_t(PPC_LOAD_U32(self + 16 + (op - 41) * 4)) < int32_t(b1 << 16 | b2 << 8 | b3) ||
                        int32_t(PPC_LOAD_U32(self + 32 + (op - 41) * 4)) > int32_t(bytes[4] << 16 | bytes[5] << 8 | bytes[6]))
                        return;
                    code += 7;
                    continue;

                case 48 ... 79: Leaf(q.key + (op - 48)); return;
                case 80: Leaf(q.key + b1); return;
                case 81: Leaf(q.key + (b1 << 8 | b2)); return;
                case 82: Leaf(q.key + (b1 << 16 | b2 << 8 | b3)); return;
                case 83: Leaf(q.key + (b1 << 24 | b2 << 16 | b3 << 8 | bytes[4])); return;

                case 96: case 97: case 98: case 99: code += 2; continue; // properties: this query does not read them
                case 100: case 101: case 102: case 103: code += 3; continue;
                case 104: case 105: case 106: case 107: code += 5; continue;

                default: // the original logs "unknown command" and repeats it forever
                    return;
                }

                const uint32_t nearCode = code + next + nearOffset;
                if (end <= low)
                {
                    if (start >= high)
                        return;
                    code = nearCode;
                    continue;
                }
                if (start < high)
                    Run(q, nearCode);
                code += next + farOffset;
            }
        }
    };
}

// (r3 query, r4 state, r5 bytecode)
PPC_FUNC(sub_82ABE640)
{
    if (PPC_LOAD_U8(0x82D55311) == 0) // Havok's one-time check of its key
    {
        __imp__sub_82ABE640(ctx, base);
        return;
    }

    const uint32_t state = ctx.r4.u32;
    MoppBoxQuery::State q;
    for (uint32_t i = 0; i < 3; i++)
    {
        q.end[i] = PPC_LOAD_U32(state + i * 4);
        q.start[i] = PPC_LOAD_U32(state + 16 + i * 4);
        q.offset[i] = PPC_LOAD_U32(state + 32 + i * 4);
    }
    q.key = PPC_LOAD_U32(state + 44);
    q.shift = PPC_LOAD_U32(state + 48);
    MoppBoxQuery{ ctx, base, ctx.r3.u32 }.Run(q, ctx.r5.u32);
}
