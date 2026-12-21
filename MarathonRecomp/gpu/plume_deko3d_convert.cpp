#include "plume_deko3d_convert.h"

namespace plume::deko3d
{
    static FormatInfo Fmt(DkImageFormat image, uint32_t bytes, uint32_t block = 1, bool depth = false, bool stencil = false)
    {
        FormatInfo info;
        info.image = image;
        info.blockWidth = block;
        info.blockHeight = block;
        info.blockBytes = bytes;
        info.depth = depth;
        info.stencil = stencil;
        return info;
    }

    FormatInfo GetFormatInfo(RenderFormat format)
    {
        switch (format)
        {
        case RenderFormat::UNKNOWN:
        case RenderFormat::MAX:
            return {};

        case RenderFormat::R32G32B32A32_TYPELESS:
        case RenderFormat::R32G32B32A32_FLOAT: return Fmt(DkImageFormat_RGBA32_Float, 16);
        case RenderFormat::R32G32B32A32_UINT: return Fmt(DkImageFormat_RGBA32_Uint, 16);
        case RenderFormat::R32G32B32A32_SINT: return Fmt(DkImageFormat_RGBA32_Sint, 16);
        case RenderFormat::R32G32B32_TYPELESS:
        case RenderFormat::R32G32B32_FLOAT: return Fmt(DkImageFormat_RGB32_Float, 12);
        case RenderFormat::R32G32B32_UINT: return Fmt(DkImageFormat_RGB32_Uint, 12);
        case RenderFormat::R32G32B32_SINT: return Fmt(DkImageFormat_RGB32_Sint, 12);
        case RenderFormat::R16G16B16A16_TYPELESS:
        case RenderFormat::R16G16B16A16_FLOAT: return Fmt(DkImageFormat_RGBA16_Float, 8);
        case RenderFormat::R16G16B16A16_UNORM: return Fmt(DkImageFormat_RGBA16_Unorm, 8);
        case RenderFormat::R16G16B16A16_UINT: return Fmt(DkImageFormat_RGBA16_Uint, 8);
        case RenderFormat::R16G16B16A16_SNORM: return Fmt(DkImageFormat_RGBA16_Snorm, 8);
        case RenderFormat::R16G16B16A16_SINT: return Fmt(DkImageFormat_RGBA16_Sint, 8);
        case RenderFormat::R32G32_TYPELESS:
        case RenderFormat::R32G32_FLOAT: return Fmt(DkImageFormat_RG32_Float, 8);
        case RenderFormat::R32G32_UINT: return Fmt(DkImageFormat_RG32_Uint, 8);
        case RenderFormat::R32G32_SINT: return Fmt(DkImageFormat_RG32_Sint, 8);
        case RenderFormat::R8G8B8A8_TYPELESS:
        case RenderFormat::R8G8B8A8_UNORM: return Fmt(DkImageFormat_RGBA8_Unorm, 4);
        case RenderFormat::R8G8B8A8_UINT: return Fmt(DkImageFormat_RGBA8_Uint, 4);
        case RenderFormat::R8G8B8A8_SNORM: return Fmt(DkImageFormat_RGBA8_Snorm, 4);
        case RenderFormat::R8G8B8A8_SINT: return Fmt(DkImageFormat_RGBA8_Sint, 4);
        case RenderFormat::B8G8R8A8_UNORM: return Fmt(DkImageFormat_BGRA8_Unorm, 4);
        case RenderFormat::R16G16_TYPELESS:
        case RenderFormat::R16G16_FLOAT: return Fmt(DkImageFormat_RG16_Float, 4);
        case RenderFormat::R16G16_UNORM: return Fmt(DkImageFormat_RG16_Unorm, 4);
        case RenderFormat::R16G16_UINT: return Fmt(DkImageFormat_RG16_Uint, 4);
        case RenderFormat::R16G16_SNORM: return Fmt(DkImageFormat_RG16_Snorm, 4);
        case RenderFormat::R16G16_SINT: return Fmt(DkImageFormat_RG16_Sint, 4);
        // R32_TYPELESS commonly backs a D32 depth texture, so its colour view is float.
        case RenderFormat::R32_TYPELESS:
        case RenderFormat::R32_FLOAT: return Fmt(DkImageFormat_R32_Float, 4);
        case RenderFormat::D32_FLOAT: return Fmt(DkImageFormat_ZF32, 4, 1, true);
        case RenderFormat::D32_FLOAT_S8_UINT: return Fmt(DkImageFormat_ZF32_X24S8, 8, 1, true, true);
        case RenderFormat::R32_UINT: return Fmt(DkImageFormat_R32_Uint, 4);
        case RenderFormat::R32_SINT: return Fmt(DkImageFormat_R32_Sint, 4);
        case RenderFormat::R8G8_TYPELESS:
        case RenderFormat::R8G8_UNORM: return Fmt(DkImageFormat_RG8_Unorm, 2);
        case RenderFormat::R8G8_UINT: return Fmt(DkImageFormat_RG8_Uint, 2);
        case RenderFormat::R8G8_SNORM: return Fmt(DkImageFormat_RG8_Snorm, 2);
        case RenderFormat::R8G8_SINT: return Fmt(DkImageFormat_RG8_Sint, 2);
        case RenderFormat::R16_TYPELESS:
        case RenderFormat::R16_FLOAT: return Fmt(DkImageFormat_R16_Float, 2);
        case RenderFormat::D16_UNORM: return Fmt(DkImageFormat_Z16, 2, 1, true);
        case RenderFormat::R16_UNORM: return Fmt(DkImageFormat_R16_Unorm, 2);
        case RenderFormat::R16_UINT: return Fmt(DkImageFormat_R16_Uint, 2);
        case RenderFormat::R16_SNORM: return Fmt(DkImageFormat_R16_Snorm, 2);
        case RenderFormat::R16_SINT: return Fmt(DkImageFormat_R16_Sint, 2);
        case RenderFormat::R8_TYPELESS:
        case RenderFormat::R8_UNORM: return Fmt(DkImageFormat_R8_Unorm, 1);
        case RenderFormat::R8_UINT: return Fmt(DkImageFormat_R8_Uint, 1);
        case RenderFormat::R8_SNORM: return Fmt(DkImageFormat_R8_Snorm, 1);
        case RenderFormat::R8_SINT: return Fmt(DkImageFormat_R8_Sint, 1);

        // DXGI B5G6R5 has R in the top bits, like Vulkan R5G6B5_PACK16; deko3d names (like Vulkan's)
        // list the most significant component first, so that is RGB565, not BGR565.
        // Not verified on hardware: the naming convention was inferred from the header only.
        case RenderFormat::B5G6R5_UNORM: return Fmt(DkImageFormat_RGB565_Unorm, 2);
        // DXGI B5G5R5A1 = A1R5G5B5 (A top, B low). deko3d only has RGB5A1/BGR5A1 (alpha low) and
        // A5BGR5 (R low), none matches, so report unsupported instead of silently swapping channels.
        case RenderFormat::B5G5R5A1_UNORM: return {};

        case RenderFormat::BC1_TYPELESS:
        case RenderFormat::BC1_UNORM: return Fmt(DkImageFormat_RGBA_BC1, 8, 4);
        case RenderFormat::BC1_UNORM_SRGB: return Fmt(DkImageFormat_RGBA_BC1_sRGB, 8, 4);
        case RenderFormat::BC2_TYPELESS:
        case RenderFormat::BC2_UNORM: return Fmt(DkImageFormat_RGBA_BC2, 16, 4);
        case RenderFormat::BC2_UNORM_SRGB: return Fmt(DkImageFormat_RGBA_BC2_sRGB, 16, 4);
        case RenderFormat::BC3_TYPELESS:
        case RenderFormat::BC3_UNORM: return Fmt(DkImageFormat_RGBA_BC3, 16, 4);
        case RenderFormat::BC3_UNORM_SRGB: return Fmt(DkImageFormat_RGBA_BC3_sRGB, 16, 4);
        case RenderFormat::BC4_TYPELESS:
        case RenderFormat::BC4_UNORM: return Fmt(DkImageFormat_R_BC4_Unorm, 8, 4);
        case RenderFormat::BC4_SNORM: return Fmt(DkImageFormat_R_BC4_Snorm, 8, 4);
        case RenderFormat::BC5_TYPELESS:
        case RenderFormat::BC5_UNORM: return Fmt(DkImageFormat_RG_BC5_Unorm, 16, 4);
        case RenderFormat::BC5_SNORM: return Fmt(DkImageFormat_RG_BC5_Snorm, 16, 4);
        case RenderFormat::BC6H_TYPELESS:
        case RenderFormat::BC6H_UF16: return Fmt(DkImageFormat_RGBA_BC6H_UF16_Float, 16, 4);
        case RenderFormat::BC6H_SF16: return Fmt(DkImageFormat_RGBA_BC6H_SF16_Float, 16, 4);
        case RenderFormat::BC7_TYPELESS:
        case RenderFormat::BC7_UNORM: return Fmt(DkImageFormat_RGBA_BC7_Unorm, 16, 4);
        case RenderFormat::BC7_UNORM_SRGB: return Fmt(DkImageFormat_RGBA_BC7_Unorm_sRGB, 16, 4);
        }
        return {};
    }

    bool GetVertexFormat(RenderFormat format, DkVtxAttribSize &size, DkVtxAttribType &type, bool &isBgra)
    {
        isBgra = false;

        switch (format)
        {
        case RenderFormat::R32G32B32A32_FLOAT: size = DkVtxAttribSize_4x32; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R32G32B32A32_UINT: size = DkVtxAttribSize_4x32; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R32G32B32A32_SINT: size = DkVtxAttribSize_4x32; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::R32G32B32_FLOAT: size = DkVtxAttribSize_3x32; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R32G32B32_UINT: size = DkVtxAttribSize_3x32; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R32G32B32_SINT: size = DkVtxAttribSize_3x32; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::R32G32_FLOAT: size = DkVtxAttribSize_2x32; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R32G32_UINT: size = DkVtxAttribSize_2x32; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R32G32_SINT: size = DkVtxAttribSize_2x32; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::R32_FLOAT: size = DkVtxAttribSize_1x32; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R32_UINT: size = DkVtxAttribSize_1x32; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R32_SINT: size = DkVtxAttribSize_1x32; type = DkVtxAttribType_Sint; return true;

        case RenderFormat::R16G16B16A16_FLOAT: size = DkVtxAttribSize_4x16; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R16G16B16A16_UNORM: size = DkVtxAttribSize_4x16; type = DkVtxAttribType_Unorm; return true;
        case RenderFormat::R16G16B16A16_UINT: size = DkVtxAttribSize_4x16; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R16G16B16A16_SNORM: size = DkVtxAttribSize_4x16; type = DkVtxAttribType_Snorm; return true;
        case RenderFormat::R16G16B16A16_SINT: size = DkVtxAttribSize_4x16; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::R16G16_FLOAT: size = DkVtxAttribSize_2x16; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R16G16_UNORM: size = DkVtxAttribSize_2x16; type = DkVtxAttribType_Unorm; return true;
        case RenderFormat::R16G16_UINT: size = DkVtxAttribSize_2x16; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R16G16_SNORM: size = DkVtxAttribSize_2x16; type = DkVtxAttribType_Snorm; return true;
        case RenderFormat::R16G16_SINT: size = DkVtxAttribSize_2x16; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::R16_FLOAT: size = DkVtxAttribSize_1x16; type = DkVtxAttribType_Float; return true;
        case RenderFormat::R16_UNORM: size = DkVtxAttribSize_1x16; type = DkVtxAttribType_Unorm; return true;
        case RenderFormat::R16_UINT: size = DkVtxAttribSize_1x16; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R16_SNORM: size = DkVtxAttribSize_1x16; type = DkVtxAttribType_Snorm; return true;
        case RenderFormat::R16_SINT: size = DkVtxAttribSize_1x16; type = DkVtxAttribType_Sint; return true;

        case RenderFormat::R8G8B8A8_UNORM: size = DkVtxAttribSize_4x8; type = DkVtxAttribType_Unorm; return true;
        case RenderFormat::R8G8B8A8_UINT: size = DkVtxAttribSize_4x8; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R8G8B8A8_SNORM: size = DkVtxAttribSize_4x8; type = DkVtxAttribType_Snorm; return true;
        case RenderFormat::R8G8B8A8_SINT: size = DkVtxAttribSize_4x8; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::B8G8R8A8_UNORM: size = DkVtxAttribSize_4x8; type = DkVtxAttribType_Unorm; isBgra = true; return true;
        case RenderFormat::R8G8_UNORM: size = DkVtxAttribSize_2x8; type = DkVtxAttribType_Unorm; return true;
        case RenderFormat::R8G8_UINT: size = DkVtxAttribSize_2x8; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R8G8_SNORM: size = DkVtxAttribSize_2x8; type = DkVtxAttribType_Snorm; return true;
        case RenderFormat::R8G8_SINT: size = DkVtxAttribSize_2x8; type = DkVtxAttribType_Sint; return true;
        case RenderFormat::R8_UNORM: size = DkVtxAttribSize_1x8; type = DkVtxAttribType_Unorm; return true;
        case RenderFormat::R8_UINT: size = DkVtxAttribSize_1x8; type = DkVtxAttribType_Uint; return true;
        case RenderFormat::R8_SNORM: size = DkVtxAttribSize_1x8; type = DkVtxAttribType_Snorm; return true;
        case RenderFormat::R8_SINT: size = DkVtxAttribSize_1x8; type = DkVtxAttribType_Sint; return true;

        default: return false;
        }
    }

    DkPrimitive ToPrimitive(RenderPrimitiveTopology topology)
    {
        switch (topology)
        {
        case RenderPrimitiveTopology::POINT_LIST: return DkPrimitive_Points;
        case RenderPrimitiveTopology::LINE_LIST: return DkPrimitive_Lines;
        case RenderPrimitiveTopology::LINE_STRIP: return DkPrimitive_LineStrip;
        case RenderPrimitiveTopology::TRIANGLE_LIST: return DkPrimitive_Triangles;
        case RenderPrimitiveTopology::TRIANGLE_STRIP: return DkPrimitive_TriangleStrip;
        case RenderPrimitiveTopology::TRIANGLE_FAN: return DkPrimitive_TriangleFan;
        case RenderPrimitiveTopology::UNKNOWN: break;
        }
        return DkPrimitive_Triangles;
    }

    DkIdxFormat ToIndexFormat(RenderFormat format)
    {
        switch (format)
        {
        case RenderFormat::R8_UINT: return DkIdxFormat_Uint8;
        case RenderFormat::R32_UINT: return DkIdxFormat_Uint32;
        default: return DkIdxFormat_Uint16; // R16_UINT and fallback
        }
    }

    DkCompareOp ToCompareOp(RenderComparisonFunction function)
    {
        switch (function)
        {
        case RenderComparisonFunction::NEVER: return DkCompareOp_Never;
        case RenderComparisonFunction::LESS: return DkCompareOp_Less;
        case RenderComparisonFunction::EQUAL: return DkCompareOp_Equal;
        case RenderComparisonFunction::LESS_EQUAL: return DkCompareOp_Lequal;
        case RenderComparisonFunction::GREATER: return DkCompareOp_Greater;
        case RenderComparisonFunction::NOT_EQUAL: return DkCompareOp_NotEqual;
        case RenderComparisonFunction::GREATER_EQUAL: return DkCompareOp_Gequal;
        case RenderComparisonFunction::ALWAYS: return DkCompareOp_Always;
        case RenderComparisonFunction::UNKNOWN: break;
        }
        return DkCompareOp_Always;
    }

    DkBlendFactor ToBlendFactor(RenderBlend blend)
    {
        switch (blend)
        {
        case RenderBlend::ZERO: return DkBlendFactor_Zero;
        case RenderBlend::ONE: return DkBlendFactor_One;
        case RenderBlend::SRC_COLOR: return DkBlendFactor_SrcColor;
        case RenderBlend::INV_SRC_COLOR: return DkBlendFactor_InvSrcColor;
        case RenderBlend::SRC_ALPHA: return DkBlendFactor_SrcAlpha;
        case RenderBlend::INV_SRC_ALPHA: return DkBlendFactor_InvSrcAlpha;
        case RenderBlend::DEST_ALPHA: return DkBlendFactor_DstAlpha;
        case RenderBlend::INV_DEST_ALPHA: return DkBlendFactor_InvDstAlpha;
        case RenderBlend::DEST_COLOR: return DkBlendFactor_DstColor;
        case RenderBlend::INV_DEST_COLOR: return DkBlendFactor_InvDstColor;
        case RenderBlend::SRC_ALPHA_SAT: return DkBlendFactor_SrcAlphaSaturate;
        case RenderBlend::BLEND_FACTOR: return DkBlendFactor_ConstColor;
        case RenderBlend::INV_BLEND_FACTOR: return DkBlendFactor_InvConstColor;
        case RenderBlend::SRC1_COLOR: return DkBlendFactor_Src1Color;
        case RenderBlend::INV_SRC1_COLOR: return DkBlendFactor_InvSrc1Color;
        case RenderBlend::SRC1_ALPHA: return DkBlendFactor_Src1Alpha;
        case RenderBlend::INV_SRC1_ALPHA: return DkBlendFactor_InvSrc1Alpha;
        case RenderBlend::UNKNOWN: break;
        }
        return DkBlendFactor_One;
    }

    DkBlendOp ToBlendOp(RenderBlendOperation operation)
    {
        switch (operation)
        {
        case RenderBlendOperation::ADD: return DkBlendOp_Add;
        case RenderBlendOperation::SUBTRACT: return DkBlendOp_Sub;
        case RenderBlendOperation::REV_SUBTRACT: return DkBlendOp_RevSub;
        case RenderBlendOperation::MIN: return DkBlendOp_Min;
        case RenderBlendOperation::MAX: return DkBlendOp_Max;
        case RenderBlendOperation::UNKNOWN: break;
        }
        return DkBlendOp_Add;
    }

    DkStencilOp ToStencilOp(RenderStencilOp operation)
    {
        switch (operation)
        {
        case RenderStencilOp::KEEP: return DkStencilOp_Keep;
        case RenderStencilOp::ZERO: return DkStencilOp_Zero;
        case RenderStencilOp::REPLACE: return DkStencilOp_Replace;
        case RenderStencilOp::INCREMENT_AND_CLAMP: return DkStencilOp_Incr;
        case RenderStencilOp::DECREMENT_AND_CLAMP: return DkStencilOp_Decr;
        case RenderStencilOp::INVERT: return DkStencilOp_Invert;
        case RenderStencilOp::INCREMENT_AND_WRAP: return DkStencilOp_IncrWrap;
        case RenderStencilOp::DECREMENT_AND_WRAP: return DkStencilOp_DecrWrap;
        case RenderStencilOp::UNKNOWN: break;
        }
        return DkStencilOp_Keep;
    }

    DkLogicOp ToLogicOp(RenderLogicOperation operation)
    {
        switch (operation)
        {
        case RenderLogicOperation::CLEAR: return DkLogicOp_Clear;
        case RenderLogicOperation::SET: return DkLogicOp_Set;
        case RenderLogicOperation::COPY: return DkLogicOp_Copy;
        case RenderLogicOperation::COPY_INVERTED: return DkLogicOp_CopyInverted;
        case RenderLogicOperation::NOOP: return DkLogicOp_NoOp;
        case RenderLogicOperation::INVERT: return DkLogicOp_Invert;
        case RenderLogicOperation::AND: return DkLogicOp_And;
        case RenderLogicOperation::NAND: return DkLogicOp_Nand;
        case RenderLogicOperation::OR: return DkLogicOp_Or;
        case RenderLogicOperation::NOR: return DkLogicOp_Nor;
        case RenderLogicOperation::XOR: return DkLogicOp_Xor;
        case RenderLogicOperation::EQUIV: return DkLogicOp_Equivalent;
        case RenderLogicOperation::AND_REVERSE: return DkLogicOp_AndReverse;
        case RenderLogicOperation::AND_INVERTED: return DkLogicOp_AndInverted;
        case RenderLogicOperation::OR_REVERSE: return DkLogicOp_OrReverse;
        case RenderLogicOperation::OR_INVERTED: return DkLogicOp_OrInverted;
        case RenderLogicOperation::UNKNOWN: break;
        }
        return DkLogicOp_Copy;
    }

    DkFace ToCullFace(RenderCullMode mode)
    {
        switch (mode)
        {
        case RenderCullMode::FRONT: return DkFace_Front;
        case RenderCullMode::BACK: return DkFace_Back;
        case RenderCullMode::NONE:
        case RenderCullMode::UNKNOWN: break;
        }
        return DkFace_None;
    }

    DkFrontFace ToFrontFace(RenderFrontFace face)
    {
        return face == RenderFrontFace::COUNTER_CLOCKWISE ? DkFrontFace_CCW : DkFrontFace_CW;
    }

    DkMsMode ToMsMode(RenderSampleCounts sampleCount)
    {
        if (sampleCount >= RenderSampleCount::COUNT_8) return DkMsMode_8x;
        if (sampleCount >= RenderSampleCount::COUNT_4) return DkMsMode_4x;
        if (sampleCount >= RenderSampleCount::COUNT_2) return DkMsMode_2x;
        return DkMsMode_1x;
    }

    DkFilter ToFilter(RenderFilter filter)
    {
        return filter == RenderFilter::NEAREST ? DkFilter_Nearest : DkFilter_Linear;
    }

    DkMipFilter ToMipFilter(RenderMipmapMode mode)
    {
        return mode == RenderMipmapMode::NEAREST ? DkMipFilter_Nearest : DkMipFilter_Linear;
    }

    DkWrapMode ToWrapMode(RenderTextureAddressMode mode)
    {
        switch (mode)
        {
        case RenderTextureAddressMode::WRAP: return DkWrapMode_Repeat;
        case RenderTextureAddressMode::MIRROR: return DkWrapMode_MirroredRepeat;
        case RenderTextureAddressMode::CLAMP: return DkWrapMode_ClampToEdge;
        case RenderTextureAddressMode::BORDER: return DkWrapMode_ClampToBorder;
        case RenderTextureAddressMode::MIRROR_ONCE: return DkWrapMode_MirrorClampToEdge;
        case RenderTextureAddressMode::UNKNOWN: break;
        }
        return DkWrapMode_Repeat;
    }

    void ToBorderColor(RenderBorderColor color, float out[4])
    {
        float rgb = color == RenderBorderColor::OPAQUE_WHITE ? 1.0f : 0.0f;
        out[0] = out[1] = out[2] = rgb;
        out[3] = (color == RenderBorderColor::TRANSPARENT_BLACK || color == RenderBorderColor::UNKNOWN) ? 0.0f : 1.0f;
    }

    DkImageSwizzle ToSwizzle(RenderSwizzle swizzle, DkImageSwizzle identity)
    {
        switch (swizzle)
        {
        case RenderSwizzle::IDENTITY: return identity;
        case RenderSwizzle::ZERO: return DkImageSwizzle_Zero;
        case RenderSwizzle::ONE: return DkImageSwizzle_One;
        case RenderSwizzle::R: return DkImageSwizzle_Red;
        case RenderSwizzle::G: return DkImageSwizzle_Green;
        case RenderSwizzle::B: return DkImageSwizzle_Blue;
        case RenderSwizzle::A: return DkImageSwizzle_Alpha;
        }
        return identity;
    }
}

#ifdef PLUME_DEKO3D_CONVERT_SELFTEST
#include <cstdio>
int main()
{
    using namespace plume;
    using namespace plume::deko3d;
    int fails = 0;
    auto check = [&](bool ok, const char *what) { if (!ok) { std::printf("FAIL %s\n", what); fails++; } };
    check(GetFormatInfo(RenderFormat::BC1_UNORM).blockBytes == 8, "BC1 bytes");
    check(GetFormatInfo(RenderFormat::BC3_UNORM).blockBytes == 16 && GetFormatInfo(RenderFormat::BC3_UNORM).blockWidth == 4, "BC3");
    check(GetFormatInfo(RenderFormat::R8G8B8A8_UNORM).blockBytes == 4, "RGBA8 bytes");
    check(GetFormatInfo(RenderFormat::B8G8R8A8_UNORM).image == DkImageFormat_BGRA8_Unorm, "BGRA8");
    check(GetFormatInfo(RenderFormat::D32_FLOAT_S8_UINT).stencil, "D32S8 stencil");
    check(GetFormatInfo(RenderFormat::UNKNOWN).image == DkImageFormat_None, "unknown");
    DkVtxAttribSize s; DkVtxAttribType t; bool bgra;
    check(GetVertexFormat(RenderFormat::B8G8R8A8_UNORM, s, t, bgra) && bgra && s == DkVtxAttribSize_4x8, "vtx bgra");
    check(!GetVertexFormat(RenderFormat::BC1_UNORM, s, t, bgra), "vtx bc1");
    check(ToIndexFormat(RenderFormat::R32_UINT) == DkIdxFormat_Uint32, "idx32");
    check(ToMsMode(RenderSampleCount::COUNT_4) == DkMsMode_4x && ToMsMode(RenderSampleCount::COUNT_16) == DkMsMode_8x, "ms");
    check(ToSwizzle(RenderSwizzle::IDENTITY, DkImageSwizzle_Blue) == DkImageSwizzle_Blue, "swz id");
    std::printf(fails ? "FAILED\n" : "OK\n");
    return fails;
}
#endif
