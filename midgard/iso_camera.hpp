#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace mid {

// ---------------------------------------------------------------------------
// IsoCamera
// ---------------------------------------------------------------------------
// A tilted top-down camera (Ragnarok / Diablo style): it looks at `target`
// from a fixed downward pitch and orbit yaw, a fixed distance away. yaw can be
// rotated in steps; distance is the zoom.
struct IsoCamera {
    glm::vec3 target{0.0f, 0.0f, 0.0f};
    float yaw = glm::radians(45.0f);    // orbit angle around the target
    float pitch = glm::radians(50.0f);  // downward tilt
    float distance = 24.0f;             // zoom
    float fov = 45.0f;

    glm::vec3 eye() const {
        const float cp = std::cos(pitch);
        const glm::vec3 dir(std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp);
        return target + dir * distance;
    }

    glm::mat4 view() const {
        return glm::lookAt(eye(), target, glm::vec3(0.0f, 1.0f, 0.0f));
    }
    glm::mat4 proj(float aspect) const {
        return glm::perspective(glm::radians(fov), aspect, 0.1f, 500.0f);
    }
};

// Unproject a screen pixel (top-left origin) onto the horizontal plane y =
// ground_y, given the combined view-projection. Returns the world point the
// cursor is hovering — the basis for click-to-move.
inline glm::vec3 screen_to_ground(double mx, double my, int fb_w, int fb_h,
                                  const glm::mat4& view_proj, float ground_y,
                                  bool& ok) {
    const float nx = static_cast<float>(2.0 * mx / fb_w - 1.0);
    const float ny = static_cast<float>(1.0 - 2.0 * my / fb_h);  // flip y
    const glm::mat4 inv = glm::inverse(view_proj);

    glm::vec4 pn = inv * glm::vec4(nx, ny, -1.0f, 1.0f);
    glm::vec4 pf = inv * glm::vec4(nx, ny, 1.0f, 1.0f);
    const glm::vec3 o = glm::vec3(pn) / pn.w;
    const glm::vec3 f = glm::vec3(pf) / pf.w;
    const glm::vec3 d = glm::normalize(f - o);

    if (std::abs(d.y) < 1e-6f) {  // ray parallel to ground
        ok = false;
        return glm::vec3(0.0f);
    }
    const float t = (ground_y - o.y) / d.y;
    ok = (t > 0.0f);
    return o + d * t;
}

// Build a world-space pick ray from a screen pixel (top-left origin).
inline void screen_ray(double mx, double my, int fb_w, int fb_h,
                       const glm::mat4& view_proj, glm::vec3& origin, glm::vec3& dir) {
    const float nx = static_cast<float>(2.0 * mx / fb_w - 1.0);
    const float ny = static_cast<float>(1.0 - 2.0 * my / fb_h);
    const glm::mat4 inv = glm::inverse(view_proj);
    glm::vec4 pn = inv * glm::vec4(nx, ny, -1.0f, 1.0f);
    glm::vec4 pf = inv * glm::vec4(nx, ny, 1.0f, 1.0f);
    origin = glm::vec3(pn) / pn.w;
    dir = glm::normalize(glm::vec3(pf) / pf.w - origin);
}

// Intersect a ray with the horizontal plane y = plane_y.
inline bool ray_plane_y(const glm::vec3& o, const glm::vec3& d, float plane_y, glm::vec3& hit) {
    if (std::abs(d.y) < 1e-6f) return false;
    const float t = (plane_y - o.y) / d.y;
    if (t < 0.0f) return false;
    hit = o + d * t;
    return true;
}

// Ray vs axis-aligned box [mn, mx]; writes the near hit distance to t_hit.
inline bool ray_aabb(const glm::vec3& o, const glm::vec3& d,
                     const glm::vec3& mn, const glm::vec3& mx, float& t_hit) {
    float tmin = 0.0f, tmax = 1e30f;
    for (int i = 0; i < 3; ++i) {
        const float inv = 1.0f / d[i];
        float t1 = (mn[i] - o[i]) * inv;
        float t2 = (mx[i] - o[i]) * inv;
        if (t1 > t2) std::swap(t1, t2);
        tmin = std::max(tmin, t1);
        tmax = std::min(tmax, t2);
        if (tmin > tmax) return false;
    }
    t_hit = tmin;
    return true;
}

}  // namespace mid
