#pragma once

#include "world/world.hpp"

#include <glm/glm.hpp>

#include <cmath>

namespace lews {

// Result of a voxel-grid raycast.
//   hit          : did we find a solid block within max_dist?
//   block_pos    : world coords of the hit block (only valid if hit).
//   face_normal  : outward normal of the face the ray entered through. Adding
//                  this to block_pos gives the empty cell on the other side
//                  of that face — i.e. where a placed block goes.
//   distance     : distance from ray origin to the entered face.
struct RayHit {
    bool hit = false;
    glm::ivec3 block_pos{0};
    glm::ivec3 face_normal{0};
    float distance = 0.0f;
};

// Amanatides & Woo voxel traversal.
//
// We step the ray through the grid one voxel at a time, always advancing
// along whichever axis has the nearest upcoming voxel boundary. Each step
// also tells us which face we entered through (the face opposite to the
// step direction).
inline RayHit voxel_raycast(const World& w,
                            const glm::vec3& origin,
                            const glm::vec3& dir,
                            float max_dist) {
    RayHit result;

    int x = static_cast<int>(std::floor(origin.x));
    int y = static_cast<int>(std::floor(origin.y));
    int z = static_cast<int>(std::floor(origin.z));

    // If we're already inside a solid block, report it with no face (can't
    // place against an unknown face, but the caller can still destroy it).
    if (is_world_block_solid(w, x, y, z)) {
        result.hit = true;
        result.block_pos = {x, y, z};
        result.face_normal = {0, 0, 0};
        result.distance = 0.0f;
        return result;
    }

    const int step_x = (dir.x > 0) ? 1 : (dir.x < 0 ? -1 : 0);
    const int step_y = (dir.y > 0) ? 1 : (dir.y < 0 ? -1 : 0);
    const int step_z = (dir.z > 0) ? 1 : (dir.z < 0 ? -1 : 0);

    // Distance (in t-space, where ray = origin + t * dir) to the next voxel
    // boundary on each axis. INFINITY for axes with zero direction.
    auto next_boundary = [](float o, int step) {
        if (step > 0)  return std::floor(o) + 1.0f - o;
        if (step < 0)  return o - std::floor(o);
        return 0.0f;
    };
    float t_max_x = (step_x != 0) ? next_boundary(origin.x, step_x) / std::abs(dir.x) : 1e30f;
    float t_max_y = (step_y != 0) ? next_boundary(origin.y, step_y) / std::abs(dir.y) : 1e30f;
    float t_max_z = (step_z != 0) ? next_boundary(origin.z, step_z) / std::abs(dir.z) : 1e30f;

    // How much t to add to cross one full voxel along each axis.
    const float t_delta_x = (step_x != 0) ? 1.0f / std::abs(dir.x) : 1e30f;
    const float t_delta_y = (step_y != 0) ? 1.0f / std::abs(dir.y) : 1e30f;
    const float t_delta_z = (step_z != 0) ? 1.0f / std::abs(dir.z) : 1e30f;

    float t = 0.0f;
    glm::ivec3 face_normal{0};

    while (t <= max_dist) {
        if (t_max_x < t_max_y && t_max_x < t_max_z) {
            x += step_x;
            t = t_max_x;
            t_max_x += t_delta_x;
            face_normal = {-step_x, 0, 0};  // we entered from -step direction
        } else if (t_max_y < t_max_z) {
            y += step_y;
            t = t_max_y;
            t_max_y += t_delta_y;
            face_normal = {0, -step_y, 0};
        } else {
            z += step_z;
            t = t_max_z;
            t_max_z += t_delta_z;
            face_normal = {0, 0, -step_z};
        }

        if (is_world_block_solid(w, x, y, z)) {
            result.hit = true;
            result.block_pos = {x, y, z};
            result.face_normal = face_normal;
            result.distance = t;
            return result;
        }
    }
    return result;
}

}
