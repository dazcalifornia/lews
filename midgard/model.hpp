#pragma once

#include "render/mesh.hpp"  // lews::Mesh, lews::Vertex

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

#include <string>
#include <utility>
#include <vector>

namespace mid {

// One material group of a model: its mesh, its diffuse texture (owned), and a
// tint (the material's base color, used when there's no texture).
struct SubMesh {
    lews::Mesh mesh;
    GLuint texture = 0;
    glm::vec3 tint{1.0f, 1.0f, 1.0f};

    SubMesh() = default;
    ~SubMesh() { if (texture) glDeleteTextures(1, &texture); }
    SubMesh(const SubMesh&) = delete;
    SubMesh& operator=(const SubMesh&) = delete;
    SubMesh(SubMesh&& o) noexcept
        : mesh(std::move(o.mesh)), texture(o.texture), tint(o.tint) {
        o.texture = 0;
    }
    SubMesh& operator=(SubMesh&& o) noexcept {
        if (this != &o) {
            if (texture) glDeleteTextures(1, &texture);
            mesh = std::move(o.mesh);
            texture = o.texture;
            tint = o.tint;
            o.texture = 0;
        }
        return *this;
    }
};

// A loaded model = a set of material groups. Move-only (owns GL resources).
struct Model {
    std::vector<SubMesh> parts;
};

// Load a .obj (with optional .mtl materials/textures) into `out`. Requires a
// current GL context (uploads meshes + textures). Returns false on failure.
bool load_model(const std::string& path, Model& out);

}  // namespace mid
