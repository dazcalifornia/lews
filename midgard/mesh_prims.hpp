#pragma once

#include "render/gfx.hpp"  // lews::Vertex

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

#include <vector>

namespace mid {

using lews::Vertex;

// A flat checkerboard ground of nx*nz tiles, centered on the origin, on y=0.
// Tile parity sets a light/dark shade so the grid reads clearly.
inline void build_ground(int nx, int nz, float tile,
                         std::vector<Vertex>& verts, std::vector<GLuint>& indices) {
    verts.clear();
    indices.clear();
    const float ox = -nx * tile * 0.5f;
    const float oz = -nz * tile * 0.5f;
    const glm::vec3 n(0.0f, 1.0f, 0.0f);

    for (int z = 0; z < nz; ++z) {
        for (int x = 0; x < nx; ++x) {
            const float shade = ((x + z) & 1) ? 1.0f : 0.82f;
            const float x0 = ox + x * tile, x1 = x0 + tile;
            const float z0 = oz + z * tile, z1 = z0 + tile;
            const GLuint base = static_cast<GLuint>(verts.size());
            verts.push_back({{x0, 0.0f, z0}, {0, 0}, shade, n});
            verts.push_back({{x1, 0.0f, z0}, {1, 0}, shade, n});
            verts.push_back({{x1, 0.0f, z1}, {1, 1}, shade, n});
            verts.push_back({{x0, 0.0f, z1}, {0, 1}, shade, n});
            indices.insert(indices.end(),
                           {base, base + 1, base + 2, base, base + 2, base + 3});
        }
    }
}

// A unit quad in the local XY plane, [0,1]x[0,1], normal +Z. Used for
// camera-facing health bars.
inline void build_quad(std::vector<Vertex>& verts, std::vector<GLuint>& indices) {
    verts.clear();
    indices.clear();
    const glm::vec3 n(0.0f, 0.0f, 1.0f);
    verts.push_back({{0, 0, 0}, {0, 0}, 1.0f, n});
    verts.push_back({{1, 0, 0}, {0, 0}, 1.0f, n});
    verts.push_back({{1, 1, 0}, {0, 0}, 1.0f, n});
    verts.push_back({{0, 1, 0}, {0, 0}, 1.0f, n});
    indices = {0, 1, 2, 0, 2, 3};
}

// A unit box spanning x,z in [-0.5, 0.5] and y in [0, 1] (feet at origin), with
// per-face normals and shade (top brightest). Scaled per entity at draw time.
inline void build_unit_box(std::vector<Vertex>& verts, std::vector<GLuint>& indices) {
    verts.clear();
    indices.clear();

    struct Face { glm::vec3 n; float shade; glm::vec3 c[4]; };
    const Face faces[6] = {
        {{ 1, 0, 0}, 0.85f, {{ .5f,0,-.5f},{ .5f,1,-.5f},{ .5f,1, .5f},{ .5f,0, .5f}}},
        {{-1, 0, 0}, 0.85f, {{-.5f,0, .5f},{-.5f,1, .5f},{-.5f,1,-.5f},{-.5f,0,-.5f}}},
        {{ 0, 1, 0}, 1.00f, {{-.5f,1,-.5f},{-.5f,1, .5f},{ .5f,1, .5f},{ .5f,1,-.5f}}},
        {{ 0,-1, 0}, 0.55f, {{-.5f,0, .5f},{-.5f,0,-.5f},{ .5f,0,-.5f},{ .5f,0, .5f}}},
        {{ 0, 0, 1}, 0.78f, {{ .5f,0, .5f},{ .5f,1, .5f},{-.5f,1, .5f},{-.5f,0, .5f}}},
        {{ 0, 0,-1}, 0.78f, {{-.5f,0,-.5f},{-.5f,1,-.5f},{ .5f,1,-.5f},{ .5f,0,-.5f}}},
    };
    for (int fi = 0; fi < 6; ++fi) {
        const Face& f = faces[fi];
        const GLuint base = static_cast<GLuint>(verts.size());
        for (int i = 0; i < 4; ++i) {
            // Stash the face index in uv.x so the shader can color each face
            // distinctly (front/back/top/bottom/left/right).
            verts.push_back({f.c[i], {static_cast<float>(fi), 0.0f}, f.shade, f.n});
        }
        indices.insert(indices.end(),
                       {base, base + 1, base + 2, base, base + 2, base + 3});
    }
}

}  // namespace mid
