#pragma once

// plume -> deko3d enum/format conversions for the Switch backend (plume_deko3d.cpp).
#include <plume_render_interface_types.h>
#include <deko3d.h>

namespace plume::deko3d
{
    struct FormatInfo
    {
        DkImageFormat image = DkImageFormat_None; // None if unsupported as an image
        uint32_t blockWidth = 1;   // texels per block (4 for BC)
        uint32_t blockHeight = 1;
        uint32_t blockBytes = 0;   // bytes per block (per texel for uncompressed)
        bool depth = false;
        bool stencil = false;
    };

    // TYPELESS formats map to the matching typed UNORM/FLOAT/UINT image format of the same size.
    FormatInfo GetFormatInfo(RenderFormat format);

    // Vertex input formats; returns false if the format can't be a vertex attribute.
    bool GetVertexFormat(RenderFormat format, DkVtxAttribSize &size, DkVtxAttribType &type, bool &isBgra);

    DkPrimitive ToPrimitive(RenderPrimitiveTopology topology);
    DkIdxFormat ToIndexFormat(RenderFormat format);
    DkCompareOp ToCompareOp(RenderComparisonFunction function);
    DkBlendFactor ToBlendFactor(RenderBlend blend);
    DkBlendOp ToBlendOp(RenderBlendOperation operation);
    DkStencilOp ToStencilOp(RenderStencilOp operation);
    DkLogicOp ToLogicOp(RenderLogicOperation operation);
    DkFace ToCullFace(RenderCullMode mode);
    // plume's CLOCKWISE/COUNTER_CLOCKWISE are in D3D (y-down) terms, like the device's OriginUpperLeft.
    DkFrontFace ToFrontFace(RenderFrontFace face);
    DkMsMode ToMsMode(RenderSampleCounts sampleCount);
    DkFilter ToFilter(RenderFilter filter);
    DkMipFilter ToMipFilter(RenderMipmapMode mode);
    DkWrapMode ToWrapMode(RenderTextureAddressMode mode);
    // Writes the border color in DkSampler's float layout.
    void ToBorderColor(RenderBorderColor color, float out[4]);
    DkImageSwizzle ToSwizzle(RenderSwizzle swizzle, DkImageSwizzle identity);
}
