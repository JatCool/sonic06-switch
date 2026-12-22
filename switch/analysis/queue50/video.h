#pragma once
// Just enough of gpu/video.h for render_command.h.
#include <cstdint>
struct GuestResource; struct GuestTexture; struct GuestSurface; struct GuestBuffer; struct GuestShader; struct GuestVertexDeclaration;
struct RenderPipeline; using XXH64_hash_t = uint64_t; enum D3DXBRENDERSTATETYPE : uint32_t {};
