#pragma once

#include "game/camera.hpp"  // Camera
#include "game/player.hpp"  // Player, Hotbar

#include <glm/glm.hpp>

// ---------------------------------------------------------------------------
// Components
// ---------------------------------------------------------------------------
//
// The gameplay state that used to be loose members on Engine now lives in the
// ECS registry as components on a single player entity. Systems (see
// game/systems.hpp) read and write them.
//
// For now the existing gameplay structs ARE the components — Camera, Player,
// and Hotbar are reused directly rather than wrapped, which keeps the port
// behaviour-preserving and lets the existing free functions in camera.hpp /
// player.hpp act as the systems' building blocks.
// LEWS_TODO(ecs): as more entity kinds appear, split Player into PlayerPhysics
// + Health, and introduce a shared Transform for anything renderable.

namespace lews {

// Mining progress: hold LMB on a block to accumulate progress proportional to
// its hardness; releasing or aiming elsewhere resets it.
struct MiningState {
    bool active = false;
    glm::ivec3 target{0};
    float progress = 0.0f;
};

// Per-player control mode. (Input edge-detection used to live here; it's now
// handled centrally by Input::pressed().)
struct PlayerControl {
    bool fly_mode = true;  // fly (free camera) vs walk (physics)
};

}  // namespace lews
