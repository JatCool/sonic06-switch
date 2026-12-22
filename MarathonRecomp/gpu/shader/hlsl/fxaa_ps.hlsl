#include "copy_common.hlsli"

// Switch only: anti-aliasing of the finished 3D frame, drawn before the game's interface (ApplyFxaa in video.cpp).
// Fast approximate anti-aliasing: find pixels with a strong brightness step, follow that edge both ways to its ends,
// and shift the sample across the edge by how close the nearer end is.
// Green stands for brightness: one gather reads it for four pixels at once. With one sample per pixel and the full
// brightness formula the pass took 1.2-2.4 ms (run63).

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space1);

static const float EdgeThreshold = 0.125;     // of the brightest neighbour
static const float EdgeThresholdMin = 0.0625; // dark areas: below this nothing is visible
static const float SubpixelAmount = 0.5;      // softening of single pixels; 1 blurs textures
static const uint SearchSteps = 4;
static const float Distances[SearchSteps] = { 1.0, 2.5, 5.5, 12.5 };

float4 shaderMain(in float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> tex = g_Texture2DDescriptorHeap[g_PushConstants.ResourceDescriptorIndex];
    SamplerState samplerState = g_SamplerDescriptorHeap[0]; // linear

    uint width, height;
    tex.GetDimensions(width, height);
    const float2 texel = 1.0 / float2(width, height);
    const float2 uv = position.xy * texel;

    // Order: (0,1) (1,1) (1,0) (0,0) of the four pixels around the point.
    const float4 bottomRight = tex.GatherGreen(samplerState, uv + 0.5 * texel);
    const float4 topLeft = tex.GatherGreen(samplerState, uv - 0.5 * texel);
    const float m = bottomRight.w;
    const float s = bottomRight.x;
    const float se = bottomRight.y;
    const float e = bottomRight.z;
    const float w = topLeft.x;
    const float n = topLeft.z;
    const float nw = topLeft.w;

    const float highest = max(m, max(max(n, s), max(w, e)));
    const float range = highest - min(m, min(min(n, s), min(w, e)));
    if (range < max(EdgeThresholdMin, highest * EdgeThreshold))
        return tex.SampleLevel(samplerState, uv, 0);

    const float ne = tex.SampleLevel(samplerState, uv + float2(1, -1) * texel, 0).g;
    const float sw = tex.SampleLevel(samplerState, uv + float2(-1, 1) * texel, 0).g;

    const float acrossRows = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m) + abs(ne + se - 2.0 * e);
    const float acrossColumns = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m) + abs(sw + se - 2.0 * s);
    const bool horizontal = acrossRows >= acrossColumns;

    // The neighbour on the other side of the edge, and the brightness halfway to it.
    const float before = horizontal ? n : w;
    const float after = horizontal ? s : e;
    const bool towardsBefore = abs(before - m) >= abs(after - m);
    const float2 across = (horizontal ? float2(0, texel.y) : float2(texel.x, 0)) * (towardsBefore ? -1.0 : 1.0);
    const float2 along = horizontal ? float2(texel.x, 0) : float2(0, texel.y);
    const float middle = 0.5 * (m + (towardsBefore ? before : after));
    const float endStep = 0.25 * max(abs(before - m), abs(after - m));

    // Between the two rows a linear sample is their average: it leaves `middle` where the edge ends.
    const float2 edge = uv + 0.5 * across;
    float back = 0.0, forth = 0.0, backLuma = 0.0, forthLuma = 0.0;
    bool backDone = false, forthDone = false;
    for (uint i = 0; i < SearchSteps && !(backDone && forthDone); i++)
    {
        if (!backDone)
        {
            back = Distances[i];
            backLuma = tex.SampleLevel(samplerState, edge - along * back, 0).g - middle;
            backDone = abs(backLuma) >= endStep;
        }
        if (!forthDone)
        {
            forth = Distances[i];
            forthLuma = tex.SampleLevel(samplerState, edge + along * forth, 0).g - middle;
            forthDone = abs(forthLuma) >= endStep;
        }
    }

    // Shift only if the edge bends towards this pixel at its nearer end.
    const bool bends = ((back < forth ? backLuma : forthLuma) < 0.0) != (m - middle < 0.0);
    const float edgeShift = bends ? 0.5 - min(back, forth) / (back + forth) : 0.0;

    const float around = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    const float contrast = smoothstep(0.0, 1.0, saturate(abs(around - m) / range));
    const float shift = max(edgeShift, contrast * contrast * SubpixelAmount);

    // The sampler wraps: keep the screen border from mixing with the opposite side.
    return tex.SampleLevel(samplerState, clamp(uv + across * shift, 0.5 * texel, 1.0 - 0.5 * texel), 0);
}
