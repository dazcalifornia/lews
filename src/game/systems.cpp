#include "game/systems.hpp"

#include "core/log.hpp"
#include "game/camera.hpp"
#include "game/components.hpp"
#include "game/player.hpp"
#include "world/raycast.hpp"

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>

namespace lews::systems {

void look_system(const Input& in, Registry& reg, Entity player) {
    apply_look_delta(reg.get<Camera>(player), in.mouse_dx(), in.mouse_dy());
}

void player_controller_system(const Input& in, Registry& reg, Entity player, float dt) {
    auto& ctrl = reg.get<PlayerControl>(player);
    auto& cam  = reg.get<Camera>(player);
    auto& pl   = reg.get<Player>(player);

    // ToggleFly flips fly/walk. Entering walk mode drops the player at the
    // camera's current position so they start where they were flying.
    if (in.pressed(Action::ToggleFly)) {
        ctrl.fly_mode = !ctrl.fly_mode;
        if (!ctrl.fly_mode) {
            pl.pos = cam.pos - glm::vec3(0.0f, pl.eye_height, 0.0f);
            pl.vel = glm::vec3(0.0f);
        }
        log::info("Mode: %s", ctrl.fly_mode ? "fly" : "walk");
    }

    if (ctrl.fly_mode) {
        apply_keyboard_move(in, cam, dt);
    } else {
        apply_player_input(in, pl, cam);
    }
}

void physics_system(Registry& reg, Entity player, World& world, float dt) {
    if (reg.get<PlayerControl>(player).fly_mode) return;
    apply_player_physics(world, reg.get<Player>(player), dt);
}

void camera_follow_system(Registry& reg, Entity player) {
    if (reg.get<PlayerControl>(player).fly_mode) return;
    reg.get<Camera>(player).pos = player_eye(reg.get<Player>(player));
}

void hotbar_system(const Input& in, Registry& reg, Entity player) {
    auto& hotbar = reg.get<Hotbar>(player);
    for (int i = 0; i < 9; ++i) {
        const Action a = static_cast<Action>(static_cast<int>(Action::Hotbar1) + i);
        if (in.held(a) && hotbar.selected != i) {
            hotbar.selected = i;
            log::info("hotbar: slot %d -> block %u", i + 1, hotbar.current());
        }
    }
}

void block_edit_system(const Input& in, Registry& reg, Entity player,
                       World& world, EventQueue& events, float dt) {
    auto& cam    = reg.get<Camera>(player);
    auto& hotbar = reg.get<Hotbar>(player);
    auto& pl     = reg.get<Player>(player);
    auto& mining = reg.get<MiningState>(player);
    auto& ctrl   = reg.get<PlayerControl>(player);

    // Mine held = chip away at the targeted block; Place pressed = one block
    // per click (Input::pressed gives the rising edge — no manual tracking).
    constexpr float kReach = 6.0f;
    const bool mining_held = in.held(Action::Mine);
    const bool place_now   = in.pressed(Action::Place);

    const RayHit hit = voxel_raycast(world, cam.pos, cam.forward(), kReach);

    if (mining_held && hit.hit) {
        if (!mining.active || mining.target != hit.block_pos) {
            mining.active = true;
            mining.target = hit.block_pos;
            mining.progress = 0.0f;
        }
        mining.progress += dt;
        // Pull the real block type from the chunk to look up its hardness.
        const int cx = world_to_chunk(mining.target.x, CHUNK_W);
        const int cz = world_to_chunk(mining.target.z, CHUNK_D);
        const Chunk* tc = world.at(cx, cz);
        std::uint8_t real_type = 0;
        if (tc && !tc->voxels.empty()) {
            const int lx = mining.target.x - cx * CHUNK_W;
            const int lz = mining.target.z - cz * CHUNK_D;
            real_type = tc->voxels[v_idx(lx, mining.target.y, lz)];
        }
        if (real_type != 0 && mining.progress >= block_hardness(real_type)) {
            set_world_block(world, mining.target.x, mining.target.y, mining.target.z, 0);
            events.push({EventType::BlockBroken, mining.target});
            mining.active = false;
            mining.progress = 0.0f;
        }
    } else {
        mining.active = false;
        mining.progress = 0.0f;
    }

    if (place_now && hit.hit
        && hit.face_normal != glm::ivec3(0)
        && hotbar.current() != 0) {
        const glm::ivec3 place = hit.block_pos + hit.face_normal;
        const bool clash = !ctrl.fly_mode &&
            block_overlaps_player(pl, place.x, place.y, place.z);
        if (!clash) {
            set_world_block(world, place.x, place.y, place.z, hotbar.current());
            events.push({EventType::BlockPlaced, place});
        }
    }
}

void respawn_system(const Input& in, Registry& reg, Entity player, EventQueue& events) {
    auto& pl   = reg.get<Player>(player);
    auto& cam  = reg.get<Camera>(player);
    auto& ctrl = reg.get<PlayerControl>(player);

    const bool dead = pl.health <= 0.0f;
    if (dead || in.pressed(Action::Respawn)) {
        respawn_player(pl);
        pl.pos = glm::vec3(0.0f, CHUNK_H + 20.0f, 0.0f);
        if (ctrl.fly_mode) cam.pos = pl.pos + glm::vec3(0.0f, pl.eye_height, 0.0f);
        events.push({dead ? EventType::PlayerDied : EventType::PlayerRespawned,
                     glm::ivec3(0)});
    }
}

StreamStats streaming_system(Registry& reg, Entity player, World& world, WorldGen& gen,
                             int gen_radius, int render_radius, int lod0_radius,
                             int unload_radius, int gen_budget, int mesh_budget,
                             ThreadPool& pool, int& out_pcx, int& out_pcz) {
    const auto& cam = reg.get<Camera>(player);
    // floor() so negative positions map to the correct chunk (int truncation
    // rounds toward 0 and breaks the negative-axis case).
    const int pcx = static_cast<int>(std::floor(cam.pos.x / CHUNK_W));
    const int pcz = static_cast<int>(std::floor(cam.pos.z / CHUNK_D));
    out_pcx = pcx;
    out_pcz = pcz;
    return stream_chunks(world, gen, pcx, pcz,
                         gen_radius, render_radius, lod0_radius, unload_radius,
                         gen_budget, mesh_budget, pool);
}

}  // namespace lews::systems
