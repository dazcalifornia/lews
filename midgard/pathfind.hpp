#pragma once

#include "tilemap.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

namespace mid {

// ---------------------------------------------------------------------------
// A* pathfinding over the tile grid
// ---------------------------------------------------------------------------
// 8-directional, using the same walkability rule as movement (blocked tiles
// and >1 step-ups are impassable). Diagonals can't cut through wall corners.
// Returns the tile path start..goal inclusive, or empty if unreachable.
inline std::vector<glm::ivec2> find_path(const TileMap& m, int sx, int sz, int gx, int gz) {
    std::vector<glm::ivec2> path;
    if (!m.in_bounds(sx, sz) || !m.in_bounds(gx, gz)) return path;
    if (m.blocked_at(gx, gz)) return path;
    if (sx == gx && sz == gz) { path.push_back({sx, sz}); return path; }

    const int W = m.w, H = m.h;
    const auto id = [&](int x, int z) { return z * W + x; };

    std::vector<float> g(W * H, 1e30f);
    std::vector<int> came(W * H, -1);
    std::vector<char> closed(W * H, 0);

    const auto heur = [&](int x, int z) {
        const float dx = std::abs(float(x - gx));
        const float dz = std::abs(float(z - gz));
        // Octile distance (admissible for 8-way movement).
        return (dx + dz) + (1.41421356f - 2.0f) * std::min(dx, dz);
    };

    using Node = std::pair<float, int>;  // (f-score, tile id)
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;
    g[id(sx, sz)] = 0.0f;
    open.push({heur(sx, sz), id(sx, sz)});

    static const int dirs[8][2] = {
        {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

    while (!open.empty()) {
        const int cur = open.top().second;
        open.pop();
        if (closed[cur]) continue;
        closed[cur] = 1;
        const int cx = cur % W, cz = cur / W;
        if (cx == gx && cz == gz) break;

        const int clv = m.level_at(cx, cz);
        for (const auto& dd : dirs) {
            const int nx = cx + dd[0], nz = cz + dd[1];
            if (!m.in_bounds(nx, nz)) continue;
            if (!tile_walkable_from(m, clv, nx, nz)) continue;
            if (dd[0] != 0 && dd[1] != 0) {  // no diagonal corner-cutting
                if (!tile_walkable_from(m, clv, cx + dd[0], cz) ||
                    !tile_walkable_from(m, clv, cx, cz + dd[1])) continue;
            }
            const float cost = (dd[0] != 0 && dd[1] != 0) ? 1.41421356f : 1.0f;
            const int nid = id(nx, nz);
            const float ng = g[cur] + cost;
            if (ng < g[nid]) {
                g[nid] = ng;
                came[nid] = cur;
                open.push({ng + heur(nx, nz), nid});
            }
        }
    }

    const int gid = id(gx, gz);
    if (came[gid] == -1) return path;  // unreachable

    for (int c = gid; c != -1; c = came[c]) path.push_back({c % W, c / W});
    std::reverse(path.begin(), path.end());
    return path;
}

// True if you can walk in a straight line from a to b (world XZ): samples the
// segment and checks every tile it crosses stays walkable from the previous.
inline bool line_of_sight(const TileMap& m, const glm::vec3& a, const glm::vec3& b) {
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = std::sqrt(dx * dx + dz * dz);
    const int steps = std::max(1, static_cast<int>(len / (m.tile * 0.25f)));
    int ptx, ptz;
    m.world_to_tile(a.x, a.z, ptx, ptz);
    int prev_lv = m.level_at(ptx, ptz);
    for (int k = 1; k <= steps; ++k) {
        const float f = static_cast<float>(k) / steps;
        int tx, tz;
        m.world_to_tile(a.x + dx * f, a.z + dz * f, tx, tz);
        if (tx == ptx && tz == ptz) continue;
        if (!tile_walkable_from(m, prev_lv, tx, tz)) return false;
        ptx = tx;
        ptz = tz;
        prev_lv = m.level_at(tx, tz);
    }
    return true;
}

// String-pulling: collapse a waypoint list to the fewest points that still keep
// line-of-sight, turning the stair-stepped grid path into straight runs.
inline std::vector<glm::vec3> smooth_path(const TileMap& m, const glm::vec3& start,
                                          const std::vector<glm::vec3>& pts) {
    std::vector<glm::vec3> out;
    if (pts.empty()) return out;

    std::vector<glm::vec3> full;
    full.reserve(pts.size() + 1);
    full.push_back(start);
    full.insert(full.end(), pts.begin(), pts.end());

    std::size_t anchor = 0;
    while (anchor + 1 < full.size()) {
        std::size_t far = anchor + 1;
        while (far + 1 < full.size() && line_of_sight(m, full[anchor], full[far + 1])) ++far;
        out.push_back(full[far]);
        anchor = far;
    }
    return out;
}

}  // namespace mid
