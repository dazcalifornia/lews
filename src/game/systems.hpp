#pragma once

#include "core/ecs.hpp"
#include "core/thread_pool.hpp"
#include "game/events.hpp"
#include "game/input.hpp"
#include "world/world.hpp"  // World, WorldGen, StreamStats

// ---------------------------------------------------------------------------
// Systems
// ---------------------------------------------------------------------------
//
// Each system is a free function over the registry (+ whatever external state
// it needs: the window for input, the world for terrain). Engine::update()
// calls them in a fixed order — that ordered call list IS the schedule.
//
// Order matters and mirrors the original update() flow:
//   look -> controller -> physics -> camera_follow -> hotbar -> block_edit
//        -> respawn -> streaming
//
// LEWS_TODO(ecs): when there are more entities, these take views instead of a
// single explicit player entity.

namespace lews::systems {

// Mouse-look: turn this frame's cursor delta into camera yaw/pitch.
void look_system(const Input& in, Registry& reg, Entity player);

// Read movement actions + the fly/walk toggle; set camera (fly) or player
// velocity (walk).
void player_controller_system(const Input& in, Registry& reg, Entity player, float dt);

// Walk-mode only: integrate gravity + resolve voxel collisions.
void physics_system(Registry& reg, Entity player, World& world, float dt);

// Walk-mode only: snap the camera to the player's eye.
void camera_follow_system(Registry& reg, Entity player);

// Number-key hotbar selection.
void hotbar_system(const Input& in, Registry& reg, Entity player);

// Raycast + mine (Mine held) / place (Place pressed). Emits block events.
void block_edit_system(const Input& in, Registry& reg, Entity player,
                       World& world, EventQueue& events, float dt);

// Respawn on death or the Respawn action. Emits player events.
void respawn_system(const Input& in, Registry& reg, Entity player, EventQueue& events);

// Bring the chunk population in line with the player's chunk; returns stats
// and writes the player's chunk coords to out_pcx/out_pcz.
StreamStats streaming_system(Registry& reg, Entity player, World& world, WorldGen& gen,
                             int gen_radius, int render_radius, int lod0_radius,
                             int unload_radius, int gen_budget, int mesh_budget,
                             ThreadPool& pool, int& out_pcx, int& out_pcz);

}  // namespace lews::systems
