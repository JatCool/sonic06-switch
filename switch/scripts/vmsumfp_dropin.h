// Drop-in for the body of the `#if defined(__aarch64__) || defined(PPC_VMX_TEST_NEON)` block in ppc_context.h (keep the #if/#endif): PPCVmxDotProductNeon is new, the old body is kept as PPCVmxDotProductNeonExact.
// Exact integer version (slow path of PPCVmxDotProductNeon below): the 48-bit products aligned as integers instead of as doubles.
template <uint32_t Terms>
inline float32x4_t PPCVmxDotProductNeonExact(float32x4_t a, float32x4_t b)
{
    const uint32x4_t wa = vreinterpretq_u32_f32(a);
    const uint32x4_t wb = vreinterpretq_u32_f32(b);
    const uint32x4_t used = vsetq_lane_u32(Terms == 4 ? ~0u : 0u, vdupq_n_u32(~0u), 0);
    const uint32x4_t ea = vandq_u32(vshrq_n_u32(wa, 23), vdupq_n_u32(0xFF));
    const uint32x4_t eb = vandq_u32(vshrq_n_u32(wb, 23), vdupq_n_u32(0xFF));

    // Infinities and NaNs.
    if (vmaxvq_u32(vandq_u32(vmaxq_u32(ea, eb), used)) == 0xFF)
    {
        const uint32_t guestA[] = { vgetq_lane_u32(wa, 3), vgetq_lane_u32(wa, 2), vgetq_lane_u32(wa, 1), vgetq_lane_u32(wa, 0) };
        const uint32_t guestB[] = { vgetq_lane_u32(wb, 3), vgetq_lane_u32(wb, 2), vgetq_lane_u32(wb, 1), vgetq_lane_u32(wb, 0) };
        return vreinterpretq_f32_u32(vdupq_n_u32(PPCVmxDotProduct(guestA, guestB, Terms)));
    }

    const uint32x4_t live = vandq_u32(vcgtq_u32(vminq_u32(ea, eb), vdupq_n_u32(0)), used);
    const uint32x4_t exponent = vandq_u32(vaddq_u32(ea, eb), live);
    const uint32_t top = vmaxvq_u32(exponent);
    const int32x4_t sign = vandq_s32(vshrq_n_s32(vreinterpretq_s32_u32(veorq_u32(wa, wb)), 31), vreinterpretq_s32_u32(used));
    const uint32_t negatives = uint32_t(-vaddvq_s32(sign));
    if (top == 0)
        return vreinterpretq_f32_u32(vdupq_n_u32(negatives == Terms ? 0x80000000 : 0));

    const uint32_t ref = 2 * negatives > Terms ? 1 : 0;
    const int32x4_t flip = vandq_s32(veorq_s32(sign, vdupq_n_s32(-int32_t(ref))), vreinterpretq_s32_u32(used));

    const uint32x4_t fraction = vdupq_n_u32(0x7FFFFF);
    const uint32x4_t implicit = vdupq_n_u32(0x800000);
    const uint32x4_t ma = vandq_u32(vorrq_u32(vandq_u32(wa, fraction), implicit), live);
    const uint32x4_t mb = vorrq_u32(vandq_u32(wb, fraction), implicit);

    // Right shift by top - exponent + 18; the instruction reads a signed byte, and 127 already shifts everything out.
    const int32x4_t shift = vnegq_s32(vminq_s32(vsubq_s32(vdupq_n_s32(int32_t(top) + 18), vreinterpretq_s32_u32(exponent)), vdupq_n_s32(127)));
    const uint64x2_t low = vshlq_u64(vmull_u32(vget_low_u32(ma), vget_low_u32(mb)), vmovl_s32(vget_low_s32(shift)));
    const uint64x2_t high = vshlq_u64(vmull_u32(vget_high_u32(ma), vget_high_u32(mb)), vmovl_s32(vget_high_s32(shift)));
    const int64x2_t sum = vaddq_s64(
        veorq_s64(vreinterpretq_s64_u64(low), vmovl_s32(vget_low_s32(flip))),
        veorq_s64(vreinterpretq_s64_u64(high), vmovl_s32(vget_high_s32(flip))));

    return vreinterpretq_f32_u32(vdupq_n_u32(PPCVmxDotProductPack(vaddvq_s64(sum), ref, int32_t(top))));
}

// Fast path: the guest sum evaluated exactly in f64 (products of two floats are exact in f64,
// scaling by 2^k and truncating are exact, the integer sums stay below 2^33), then packed in f64.
// Anything unusual (inf/NaN, zero result, result outside the normal float range, all terms zero) takes the integer code.
template <uint32_t Terms>
inline float32x4_t PPCVmxDotProductNeon(float32x4_t a, float32x4_t b)
{
    uint32x4_t wa = vreinterpretq_u32_f32(a);
    uint32x4_t wb = vreinterpretq_u32_f32(b);
    if (Terms == 3)
    {
        wa = vsetq_lane_u32(0, wa, 0);
        wb = vsetq_lane_u32(0, wb, 0);
    }

    // Zero and denormal inputs are zero for the guest; inf/NaN stay and poison the sum.
    const uint32x4_t expMask = vdupq_n_u32(0x7F800000);
    const uint32x4_t na = vtstq_u32(wa, expMask);
    const uint32x4_t nb = vtstq_u32(wb, expMask);
    const uint32x4_t fa = vandq_u32(wa, na);
    const uint32x4_t fb = vandq_u32(wb, nb);
    const uint32x4_t sum = vandq_u32(vaddq_u32(vandq_u32(wa, expMask), vandq_u32(wb, expMask)), vandq_u32(na, nb));

    // top << 23 in every lane; q = 2^(top - 282) is the unit of the guest's fixed point.
    uint32x4_t top = vpmaxq_u32(sum, sum);
    top = vpmaxq_u32(top, top);
    const uint64x2_t top52 = vshll_n_u32(vget_low_u32(top), 29);
    const float64x2_t scale = vreinterpretq_f64_u64(vsubq_u64(vdupq_n_u64(1305ull << 52), top52));
    const float64x2_t unit = vreinterpretq_f64_u64(vaddq_u64(top52, vdupq_n_u64(741ull << 52)));

    const float32x4_t xa = vreinterpretq_f32_u32(fa);
    const float32x4_t xb = vreinterpretq_f32_u32(fb);
    const float64x2_t lo = vrndq_f64(vmulq_f64(vmulq_f64(vcvt_f64_f32(vget_low_f32(xa)), vcvt_f64_f32(vget_low_f32(xb))), scale));
    const float64x2_t hi = vrndq_f64(vmulq_f64(vmulq_f64(vcvt_high_f64_f32(xa), vcvt_high_f64_f32(xb)), scale));

    // Guest: term = same sign as the majority ? v : -v-1. With w = sum(trunc) - negatives and u = w + (ref ? Terms - .5 : .5),
    // the result sign is sign(u) and the magnitude |u| - .5.
    const int64_t negatives = vaddlvq_s32(vshrq_n_s32(vreinterpretq_s32_u32(veorq_u32(wa, wb)), 31));
    const double w = vaddvq_f64(vaddq_f64(lo, hi)) + double(negatives);
    const double u = w + (double(negatives) < -0.5 * Terms ? Terms - 0.5 : 0.5);
    // Signed value u - copysign(.5, u); clearing the low 29 mantissa bits truncates it to 24 bits.
    const double v = u - (u < 0 ? -0.5 : 0.5);
    const double r = vget_lane_f64(vreinterpret_f64_u64(vand_u64(vreinterpret_u64_f64(vdup_n_f64(v)), vdup_n_u64(~((1ull << 29) - 1)))), 0) * vgetq_lane_f64(unit, 0);
    const double ar = __builtin_fabs(r);
    if (__builtin_expect(!(ar >= 0x1p-126 & ar < 0x1p128), 0))
    {
        if (vgetq_lane_u32(top, 0) == 0)
        {
            // Every term is zero; inf/NaN inputs would have made u non-finite.
            if (u - u == 0.0)
                return vreinterpretq_f32_u32(vdupq_n_u32(negatives == -int64_t(Terms) ? 0x80000000 : 0));
        }
        else if (r == 0.0)
            return vdupq_n_f32(0.0f); // exact cancellation
        return PPCVmxDotProductNeonExact<Terms>(a, b);
    }

    return vdupq_n_f32(float(r));
}
