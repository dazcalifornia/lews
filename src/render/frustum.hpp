#pragma once

#include <glm/glm.hpp>

#include <cmath>

namespace lews {

// ---------------------------------------------------------------------------
// Frustum
// ---------------------------------------------------------------------------
// Six view-frustum planes extracted from a view-projection matrix
// (Gribb–Hartmann). Each plane is (nx, ny, nz, d) normalized; a point p is
// inside the half-space when dot(n, p) + d >= 0, and inside the frustum when
// it's inside all six.
struct Frustum {
    glm::vec4 planes[6];  // left, right, bottom, top, near, far

    static Frustum from_view_proj(const glm::mat4& m) {
        // glm is column-major (m[col][row]); row i = (m[0][i], m[1][i],
        // m[2][i], m[3][i]).
        const glm::vec4 rx(m[0][0], m[1][0], m[2][0], m[3][0]);
        const glm::vec4 ry(m[0][1], m[1][1], m[2][1], m[3][1]);
        const glm::vec4 rz(m[0][2], m[1][2], m[2][2], m[3][2]);
        const glm::vec4 rw(m[0][3], m[1][3], m[2][3], m[3][3]);

        Frustum f;
        f.planes[0] = rw + rx;  // left
        f.planes[1] = rw - rx;  // right
        f.planes[2] = rw + ry;  // bottom
        f.planes[3] = rw - ry;  // top
        f.planes[4] = rw + rz;  // near
        f.planes[5] = rw - rz;  // far
        for (auto& p : f.planes) {
            const float len = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            if (len > 0.0f) p /= len;
        }
        return f;
    }

    // True if the axis-aligned box [mn, mx] is at least partially inside.
    // Tests the box's "positive vertex" against each plane — the standard
    // conservative AABB-vs-frustum test (no false negatives).
    bool intersects_aabb(const glm::vec3& mn, const glm::vec3& mx) const {
        for (const glm::vec4& p : planes) {
            const glm::vec3 pv(p.x >= 0.0f ? mx.x : mn.x,
                               p.y >= 0.0f ? mx.y : mn.y,
                               p.z >= 0.0f ? mx.z : mn.z);
            if (p.x * pv.x + p.y * pv.y + p.z * pv.z + p.w < 0.0f) return false;
        }
        return true;
    }
};

}  // namespace lews
