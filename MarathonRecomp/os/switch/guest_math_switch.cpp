#include "ppc_context.h"
#include <arm/neon.h>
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
