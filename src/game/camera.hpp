#pragma once

#include "game/input.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

namespace lews {

// Camera state stored as Euler angles. We recompute the forward/right vectors
// from yaw+pitch every frame, rather than maintaining a basis matrix that
// would drift due to floating-point error.
//
// Conventions:
//   * Right-handed, +Y up.
//   * yaw = 0  -> looking down -Z.
//   * pitch positive = looking up. Clamped to (-89, +89) deg to avoid the
//     gimbal-lock flip at exactly 90.
struct Camera {
    glm::vec3 pos{0.0f, 5.0f, 10.0f};
    float yaw   = 0.0f;
    float pitch = 0.0f;
    float fov_deg = 70.0f;

    glm::vec3 forward() const {
        const float cp = std::cos(pitch);
        return glm::normalize(glm::vec3(std::sin(yaw) * cp,
                                        std::sin(pitch),
                                        -std::cos(yaw) * cp));
    }
    glm::vec3 right() const {
        return glm::normalize(glm::cross(forward(), glm::vec3(0.0f, 1.0f, 0.0f)));
    }
};

// Apply a mouse-look delta (pixels) to the camera's yaw/pitch.
inline void apply_look_delta(Camera& cam, float dx, float dy) {
    const float sens = 0.0025f;
    cam.yaw   += dx * sens;
    cam.pitch -= dy * sens;  // screen-y grows downward; flip for "up = up"

    const float lim = glm::radians(89.0f);
    cam.pitch = glm::clamp(cam.pitch, -lim, lim);
}

// Free-fly movement (fly mode): WASD + up/down, with sprint.
inline void apply_keyboard_move(const Input& in, Camera& cam, float dt) {
    const glm::vec3 fwd   = cam.forward();
    const glm::vec3 right = cam.right();
    const glm::vec3 world_up(0.0f, 1.0f, 0.0f);

    const float speed = in.held(Action::Sprint) ? 60.0f : 15.0f;

    if (in.held(Action::MoveForward)) cam.pos += fwd      * speed * dt;
    if (in.held(Action::MoveBack))    cam.pos -= fwd      * speed * dt;
    if (in.held(Action::MoveRight))   cam.pos += right    * speed * dt;
    if (in.held(Action::MoveLeft))    cam.pos -= right    * speed * dt;
    if (in.held(Action::Up))          cam.pos += world_up * speed * dt;
    if (in.held(Action::Down))        cam.pos -= world_up * speed * dt;
}

}
