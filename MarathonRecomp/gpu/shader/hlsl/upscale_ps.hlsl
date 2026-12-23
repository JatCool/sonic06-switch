#include "copy_common.hlsli"

// Switch only: the finished 1280x720 3D frame made 1920x1080 for the TV, drawn before the game's interface
// (ApplyUpscale in video.cpp). Enlarges along the edges and sharpens in one pass, after Qualcomm's Snapdragon Game Super
// Resolution 1; AMD FSR 1 needs two
// and, with the rest of the 1920x1080 output, took 3.5-4 ms at 921 MHz (run72).
//
// Copyright (c) 2023, Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space1);

static const float Scale = 1280.0 / 1920.0;
static const float EdgeThreshold = 12.0 / 255.0;
static const float Sharpness = 1.5;
static const float MostChange = 23.0 / 255.0;

// Weights of four pixels at once; x, y: their distance from the new pixel; c: their brightness.
void Tap(inout float sum, inout float total, float4 x, float4 y, float4 c, float2 dir, float strength)
{
    const float4 across = x * dir.y + y * dir.x;
    const float4 d = x * x + y * y + across * across * (0.7 * saturate(c * c * strength) - 1.0);
    const float4 a = d - 4.0;
    const float4 weight = (d * a - a) * a * a;
    sum += dot(weight, c);
    total += dot(weight, 1.0);
}

float4 shaderMain(in float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> tex = g_Texture2DDescriptorHeap[g_PushConstants.ResourceDescriptorIndex];
    SamplerState samplerState = g_SamplerDescriptorHeap[0]; // linear, clamped below: it wraps

    const float2 texel = 1.0 / float2(1280.0, 720.0);
    const float2 source = position.xy * Scale;
    const float2 corner = floor(source - 0.5); // f
    const float2 p = source - 0.5 - corner;
    const float2 low = texel, high = 1.0 - texel;

    //     b c
    //   e f g h      the new pixel is between f, g, j and k; green stands for brightness
    //   i j k l
    //     n o
    const float3 color = tex.SampleLevel(samplerState, clamp(source * texel, 0.5 * texel, 1.0 - 0.5 * texel), 0).rgb;
    float4 left = tex.GatherGreen(samplerState, clamp((corner + float2(0, 1)) * texel, low, high)); // i j f e
    if (abs(left.z - left.y) + abs(color.g - left.y) + abs(color.g - left.z) < EdgeThreshold)
        return float4(color, 1.0);

    float4 right = tex.GatherGreen(samplerState, clamp((corner + float2(2, 1)) * texel, low, high)); // k l h g
    float4 ends = float4(tex.GatherGreen(samplerState, clamp((corner + float2(1, -1)) * texel, low, high)).xy, // b c
        tex.GatherGreen(samplerState, clamp((corner + float2(1, 3)) * texel, low, high)).wz); // n o

    const float mean = 0.25 * (left.y + left.z + right.x + right.w);
    left -= mean;
    right -= mean;
    ends -= mean;
    const float spread = 10.14185 / dot(abs(left) + abs(right) + abs(ends), 1.0);

    const float falling = right.x - left.z, rising = right.w - left.y;
    float2 dir = float2(falling + rising, falling - rising);
    dir *= rsqrt(dot(dir, dir) + 3.07574e-05);

    float sum = 0.0, total = 0.0;
    Tap(sum, total, float4(0, 1, 0, 1) - p.x, float4(-1, -1, 2, 2) - p.y, ends, dir, spread * spread);
    Tap(sum, total, float4(-1, 0, 0, -1) - p.x, float4(1, 1, 0, 0) - p.y, left, dir, spread * spread);
    Tap(sum, total, float4(1, 2, 2, 1) - p.x, float4(1, 1, 0, 0) - p.y, right, dir, spread * spread);

    // No ringing: stay between the four nearest pixels.
    const float lowest = min(min(left.y, left.z), min(right.x, right.w));
    const float highest = max(max(left.y, left.z), max(right.x, right.w));
    const float change = clamp(Sharpness * sum / total, lowest, highest) - (color.g - mean);
    return float4(saturate(color + clamp(change, -MostChange, MostChange)), 1.0);
}
