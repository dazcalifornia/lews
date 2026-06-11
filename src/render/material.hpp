#pragma once

#include "render/assets.hpp"

namespace lews {

// ---------------------------------------------------------------------------
// Material
// ---------------------------------------------------------------------------
// A handle to a shader plus the texture it samples (bound to unit 0). Both are
// owned by the Assets registry; a Material just names them, so it's trivially
// copyable and survives shader hot-reloads (the handle stays valid while the
// underlying program is swapped).
struct Material {
    ShaderHandle shader;
    TextureHandle texture;
};

}  // namespace lews
