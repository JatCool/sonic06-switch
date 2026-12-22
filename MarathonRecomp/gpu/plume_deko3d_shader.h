#pragma once

// Contract between the Switch shader build (DKSH generation) and the deko3d plume backend.
//
// On Switch, createShader() receives either a raw DKSH, or this header followed by a DKSH. The header carries
// the vertex input remap: uam allows only 16 input locations, so the converter compacts the guest's locations
// and the backend places the pipeline's vertex attributes accordingly. A guest vertex shader is followed by a second
// header and DKSH: the same shader with the position as its only output, for pipelines with no pixel shader.
//
// Resource bindings the converted shaders use (per stage):
//   UBO 0: vertex shader constants   UBO 1: pixel shader constants   UBO 2: shared constants
//     (bound by address through setGraphicsRootDescriptor(…, 0/1/2))
//   UBO 3: spec constants (uint, from the pipeline's specConstants; owned by the backend)
//   UBO 4: push constants (from set*PushConstants; owned by the backend)
//   SSBO 0: the read-write structured buffer of a buffer descriptor set (conditional survey)
//   Textures/samplers: bindless handles = image index | (sampler index << 20), indices are the
//   game's descriptor heap indices (the backend binds the texture/sampler descriptor sets as deko3d
//   image/sampler descriptor sets).

#include <cstdint>

namespace plume::deko3d
{
    constexpr uint32_t DkshWrapperMagic = 0x4B44524D; // "MRDK"
    constexpr uint8_t VertexInputUnused = 0xFF;
    constexpr uint32_t MaxVertexInputs = 32;

    constexpr uint32_t UboVertexConstants = 0;
    constexpr uint32_t UboPixelConstants = 1;
    constexpr uint32_t UboSharedConstants = 2;
    constexpr uint32_t UboSpecConstants = 3;
    constexpr uint32_t UboPushConstants = 4;
    constexpr uint32_t SsboReadWrite = 0;

    struct DkshWrapperHeader
    {
        uint32_t magic;                              // DkshWrapperMagic
        uint32_t dkshSize;                           // bytes of DKSH following this header
        uint8_t vertexInputRemap[MaxVertexInputs];   // [guest location] = deko location or VertexInputUnused
    };
}
