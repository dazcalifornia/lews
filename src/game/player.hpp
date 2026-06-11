#pragma once

#include <glm/glm.hpp>

#include "game/camera.hpp"
#include "game/input.hpp"
#include "world/world.hpp"

#include <cmath>

namespace lews {

// ---------------------------------------------------------------------------
// Player
// ---------------------------------------------------------------------------
//
// AABB-on-voxels collision. Player position is the *feet* center; the
// hitbox extends up by `height` and outward by `half_width` on x/z. Eye
// position is feet + (0, eye_height, 0) — that's where the camera lives.
//
// Movement style is "walk + jump":
//   * WASD sets horizontal velocity directly (no momentum).
//   * Gravity pulls velocity.y down each frame.
//   * Space sets a positive velocity.y, but only when on_ground.
//   * Shift sprints (faster horizontal speed).
//
// Collision is resolved one axis at a time. We integrate velocity per axis,
// check if the new AABB overlaps any solid voxel, and if so revert that axis
// and zero the velocity component. Order is X -> Y -> Z; this gives the
// classic "wall stops horizontal, ground stops vertical, no tunneling at
// normal speeds" behavior.

struct Player {
    glm::vec3 pos{0.0f, 0.0f, 0.0f};   // feet position
    glm::vec3 vel{0.0f, 0.0f, 0.0f};
    float half_width = 0.30f;
    float height     = 1.80f;
    float eye_height = 1.62f;
    bool  on_ground  = false;

    // Health, 0..max_health. Fall damage applies on landing; respawn brings
    // it back to max.
    float health     = 20.0f;
    float max_health = 20.0f;

    // We need the velocity at the moment of touchdown to compute fall damage,
    // but apply_player_physics zeroes vel.y the same frame it sets on_ground.
    // So we stash the last frame's vel.y here.
    float vel_y_prev = 0.0f;
};

inline bool aabb_overlaps_solid(const World& w,
                                const glm::vec3& min,
                                const glm::vec3& max) {
    // Tiny inset so a hitbox that exactly touches a voxel boundary doesn't
    // register as a collision with the next voxel over.
    constexpr float eps = 1e-4f;
    const int x0 = static_cast<int>(std::floor(min.x + eps));
    const int x1 = static_cast<int>(std::floor(max.x - eps));
    const int y0 = static_cast<int>(std::floor(min.y + eps));
    const int y1 = static_cast<int>(std::floor(max.y - eps));
    const int z0 = static_cast<int>(std::floor(min.z + eps));
    const int z1 = static_cast<int>(std::floor(max.z - eps));
    for (int wy = y0; wy <= y1; ++wy) {
        for (int wz = z0; wz <= z1; ++wz) {
            for (int wx = x0; wx <= x1; ++wx) {
                if (is_world_block_solid(w, wx, wy, wz)) return true;
            }
        }
    }
    return false;
}

inline void try_move_axis(const World& w, Player& p, int axis, float delta) {
    if (delta == 0.0f) return;
    glm::vec3 new_pos = p.pos;
    new_pos[axis] += delta;

    const glm::vec3 min(new_pos.x - p.half_width,
                        new_pos.y,
                        new_pos.z - p.half_width);
    const glm::vec3 max(new_pos.x + p.half_width,
                        new_pos.y + p.height,
                        new_pos.z + p.half_width);

    if (aabb_overlaps_solid(w, min, max)) {
        // Hit something. If we were moving down on Y, we landed; if up, we
        // bonked the ceiling. Either way, zero this component and don't move.
        if (axis == 1 && delta < 0.0f) p.on_ground = true;
        p.vel[axis] = 0.0f;
        return;
    }
    p.pos = new_pos;
}

inline void apply_player_physics(const World& w, Player& p, float dt) {
    // Cap dt so a stalled frame doesn't tunnel us through the floor.
    if (dt > 0.05f) dt = 0.05f;

    constexpr float gravity = 32.0f;
    constexpr float terminal = 60.0f;
    const bool was_on_ground = p.on_ground;
    p.vel_y_prev = p.vel.y;
    p.vel.y -= gravity * dt;
    if (p.vel.y < -terminal) p.vel.y = -terminal;

    // Assume falling; the Y-axis move below sets on_ground if we land.
    p.on_ground = false;
    try_move_axis(w, p, 0, p.vel.x * dt);
    try_move_axis(w, p, 1, p.vel.y * dt);
    try_move_axis(w, p, 2, p.vel.z * dt);

    // Fall damage: only on a fresh landing (wasn't on ground last frame).
    // Speeds below ~9 m/s come from normal jumps; ignore those.
    if (p.on_ground && !was_on_ground) {
        const float speed = -p.vel_y_prev;  // positive = falling
        if (speed > 9.0f) {
            p.health -= (speed - 9.0f) * 0.5f;
            if (p.health < 0.0f) p.health = 0.0f;
        }
    }
}

inline void respawn_player(Player& p) {
    p.health = p.max_health;
    p.vel = glm::vec3(0.0f);
}

// Read WASD/Space/Shift and convert to a target horizontal velocity using
// the camera's yaw (so "forward" is wherever you're looking, projected onto
// the ground plane). Vertical velocity is left to gravity + jumping.
inline void apply_player_input(const Input& in, Player& p, const Camera& cam) {
    // Horizontal forward, with the pitch component removed so looking up/down
    // doesn't slow you on flat ground.
    glm::vec3 fwd_h = cam.forward();
    fwd_h.y = 0.0f;
    const float fwd_len = glm::length(fwd_h);
    if (fwd_len > 1e-5f) fwd_h /= fwd_len;
    const glm::vec3 right_h = glm::normalize(glm::cross(fwd_h, glm::vec3(0,1,0)));

    glm::vec3 want(0.0f);
    if (in.held(Action::MoveForward)) want += fwd_h;
    if (in.held(Action::MoveBack))    want -= fwd_h;
    if (in.held(Action::MoveRight))   want += right_h;
    if (in.held(Action::MoveLeft))    want -= right_h;

    const float speed = in.held(Action::Sprint) ? 8.5f : 4.5f;
    if (glm::length(want) > 1e-5f) want = glm::normalize(want) * speed;

    p.vel.x = want.x;
    p.vel.z = want.z;

    if (in.held(Action::Up) && p.on_ground) {
        p.vel.y = 9.0f;  // ~1.27 block jump height with gravity = 32
        p.on_ground = false;
    }
}

inline glm::vec3 player_eye(const Player& p) {
    return p.pos + glm::vec3(0.0f, p.eye_height, 0.0f);
}

// True if the unit block at integer world position (wx, wy, wz) would
// overlap the player's AABB. Used to refuse a block placement that would
// suffocate the player.
inline bool block_overlaps_player(const Player& p, int wx, int wy, int wz) {
    const glm::vec3 bmin(wx,     wy,     wz);
    const glm::vec3 bmax(wx + 1, wy + 1, wz + 1);
    const glm::vec3 pmin(p.pos.x - p.half_width, p.pos.y,            p.pos.z - p.half_width);
    const glm::vec3 pmax(p.pos.x + p.half_width, p.pos.y + p.height, p.pos.z + p.half_width);
    return !(bmax.x <= pmin.x || bmin.x >= pmax.x ||
             bmax.y <= pmin.y || bmin.y >= pmax.y ||
             bmax.z <= pmin.z || bmin.z >= pmax.z);
}

// ---------------------------------------------------------------------------
// Hotbar — the row of 9 selectable block types at the bottom of Minecraft.
// ---------------------------------------------------------------------------
struct Hotbar {
    // Block type IDs. 0 = empty slot (acts as "nothing to place"); 1=grass,
    // 2=dirt, 3=stone (matches the block_color / tile_for tables).
    std::uint8_t slots[9] = {1, 2, 3, 0, 0, 0, 0, 0, 0};
    int selected = 0;

    std::uint8_t current() const { return slots[selected]; }
};

}

