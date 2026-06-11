#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <vector>

// Midgard (Ragnarok-like) gameplay components, stored in the reused lews ECS.
namespace mid {

// World position (feet on the ground) + facing angle.
struct Transform {
    glm::vec3 pos{0.0f};
    float yaw = 0.0f;
};

// Click-to-move destination. While active, the move system walks the entity's
// Transform toward dest at `speed` and clears it on arrival.
struct MoveTarget {
    glm::vec3 dest{0.0f};
    bool active = false;
    float speed = 6.0f;
};

// Placeholder visual: an axis-aligned box of `size` (width, height, depth)
// standing on the ground, tinted `color`. Real models/sprites come later.
struct BoxRender {
    glm::vec3 size{0.7f, 1.8f, 0.7f};
    glm::vec3 color{0.8f, 0.8f, 0.8f};
};

// Hit points. Drawn as a floating bar above the entity; regenerates slowly.
struct Health {
    float hp = 100.0f;
    float max_hp = 100.0f;
};

// Mana — spent to cast skills; regenerates slowly.
struct Mana {
    float mp = 50.0f;
    float max_mp = 50.0f;
};

// A sequence of world-space waypoints (from A*) the entity walks in order.
struct Path {
    std::vector<glm::vec3> pts;
    std::size_t i = 0;
    bool active = false;
};

// Monster AI: detect the player within `range`, chase, and attack within
// `attack_range` every `attack_cd` seconds.
struct Aggro {
    float range = 8.0f;
    float attack_range = 1.6f;
    float damage = 6.0f;
    float attack_cd = 1.0f;
    float cooldown = 0.0f;  // time until this monster's next hit
};

}  // namespace mid
