#pragma once

#include <plume_render_interface.h>

namespace plume
{
    // deko3d (Nintendo Switch) backend. It reports SPIR-V as its shader format so the game keeps its Vulkan
    // code path, but createShader() takes DKSH binaries (see plume_deko3d_shader.h for the contract).
    std::unique_ptr<RenderInterface> CreateDeko3DInterface();
}
