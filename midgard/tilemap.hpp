#pragma once

#include "render/gfx.hpp"  // lews::Vertex
#include "FastNoiseLite.h"

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mid {

using lews::Vertex;

// ---------------------------------------------------------------------------
// TileMap
// ---------------------------------------------------------------------------
// A flat grid of tiles, each with an integer height `level` (so terrain rises
// in steps) and a `blocked` flag (impassable obstacles). Centered on the
// origin. Movement may step up/down one level between adjacent tiles; bigger
// jumps and blocked tiles stop you.
struct TileMap {
    int w = 0, h = 0;
    float tile = 1.0f;
    float step = 0.6f;  // world height per level

    std::vector<int> level;            // size w*h
    std::vector<std::uint8_t> blocked; // size w*h, 1 = wall/obstacle

    int idx(int tx, int tz) const { return tz * w + tx; }
    bool in_bounds(int tx, int tz) const { return tx >= 0 && tz >= 0 && tx < w && tz < h; }
    int level_at(int tx, int tz) const { return in_bounds(tx, tz) ? level[idx(tx, tz)] : 0; }
    bool blocked_at(int tx, int tz) const {
        return !in_bounds(tx, tz) || blocked[idx(tx, tz)] != 0;
    }
    float y_at_level(int lv) const { return lv * step; }

    float origin_x() const { return -w * tile * 0.5f; }
    float origin_z() const { return -h * tile * 0.5f; }
    float tile_center_x(int tx) const { return origin_x() + (tx + 0.5f) * tile; }
    float tile_center_z(int tz) const { return origin_z() + (tz + 0.5f) * tile; }

    void world_to_tile(float wx, float wz, int& tx, int& tz) const {
        tx = static_cast<int>(std::floor((wx - origin_x()) / tile));
        tz = static_cast<int>(std::floor((wz - origin_z()) / tile));
    }
    // Top-surface height at a world position (0 outside the map).
    float ground_y(float wx, float wz) const {
        int tx, tz;
        world_to_tile(wx, wz, tx, tz);
        return in_bounds(tx, tz) ? y_at_level(level[idx(tx, tz)]) : 0.0f;
    }
};

// Can you walk from a tile at `from_level` into tile (tx,tz)?
// You may step UP at most one level, but drop DOWN any height (walk off ledges).
inline bool tile_walkable_from(const TileMap& m, int from_level, int tx, int tz) {
    if (m.blocked_at(tx, tz)) return false;
    return (m.level_at(tx, tz) - from_level) <= 1;
}

// Build the ground mesh: a top quad per tile at its height, plus vertical
// "riser" quads wherever a tile is higher than a neighbor, so steps are visible.
inline void build_tilemap_mesh(const TileMap& m,
                               std::vector<Vertex>& verts, std::vector<GLuint>& indices) {
    verts.clear();
    indices.clear();

    auto quad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d,
                    glm::vec3 n, float shade) {
        const GLuint base = static_cast<GLuint>(verts.size());
        verts.push_back({a, {0, 0}, shade, n});
        verts.push_back({b, {0, 0}, shade, n});
        verts.push_back({c, {0, 0}, shade, n});
        verts.push_back({d, {0, 0}, shade, n});
        indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };

    for (int tz = 0; tz < m.h; ++tz) {
        for (int tx = 0; tx < m.w; ++tx) {
            const int lv = m.level[m.idx(tx, tz)];
            const float y = m.y_at_level(lv);
            const float x0 = m.origin_x() + tx * m.tile, x1 = x0 + m.tile;
            const float z0 = m.origin_z() + tz * m.tile, z1 = z0 + m.tile;
            const float shade = ((tx + tz) & 1) ? 1.0f : 0.82f;

            quad({x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, {0, 1, 0}, shade);

            // Risers down to any lower neighbour (darker so the step reads).
            const int lpx = m.level_at(tx + 1, tz);
            const int lnx = m.level_at(tx - 1, tz);
            const int lpz = m.level_at(tx, tz + 1);
            const int lnz = m.level_at(tx, tz - 1);
            if (lpx < lv) { const float ny = m.y_at_level(lpx);
                quad({x1, y, z0}, {x1, y, z1}, {x1, ny, z1}, {x1, ny, z0}, {1, 0, 0}, 0.5f); }
            if (lnx < lv) { const float ny = m.y_at_level(lnx);
                quad({x0, y, z1}, {x0, y, z0}, {x0, ny, z0}, {x0, ny, z1}, {-1, 0, 0}, 0.5f); }
            if (lpz < lv) { const float ny = m.y_at_level(lpz);
                quad({x1, y, z1}, {x0, y, z1}, {x0, ny, z1}, {x1, ny, z1}, {0, 0, 1}, 0.45f); }
            if (lnz < lv) { const float ny = m.y_at_level(lnz);
                quad({x0, y, z0}, {x1, y, z0}, {x1, ny, z0}, {x0, ny, z0}, {0, 0, -1}, 0.45f); }
        }
    }
}

// A procedural rolling map: noise-based hills/valleys, slope-limited so it
// stays fully walkable (ramps, never impassable cliffs), with a flat spawn pad
// and a few obstacle rocks.
inline TileMap make_sample_map() {
    TileMap m;
    m.w = 48;
    m.h = 48;
    m.tile = 1.0f;
    m.step = 0.5f;
    m.level.assign(m.w * m.h, 0);
    m.blocked.assign(m.w * m.h, 0);

    constexpr int kMaxLevel = 5;

    FastNoiseLite noise;
    noise.SetSeed(20240605);
    noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
    noise.SetFrequency(0.07f);
    noise.SetFractalType(FastNoiseLite::FractalType_FBm);
    noise.SetFractalOctaves(3);

    for (int z = 0; z < m.h; ++z) {
        for (int x = 0; x < m.w; ++x) {
            const float n = noise.GetNoise(static_cast<float>(x), static_cast<float>(z));
            int lv = static_cast<int>(std::lround((n * 0.5f + 0.5f) * kMaxLevel));
            lv = std::max(0, std::min(kMaxLevel, lv));
            m.level[m.idx(x, z)] = lv;
        }
    }

    // Flat spawn pad at the centre (where the player starts).
    const int cx = m.w / 2, cz = m.h / 2;
    for (int z = cz - 2; z <= cz + 2; ++z)
        for (int x = cx - 2; x <= cx + 2; ++x)
            if (m.in_bounds(x, z)) m.level[m.idx(x, z)] = 1;

    // Slope-limit: no tile more than one level above its lowest neighbour, so
    // every height is reachable by stepping up (smooth ramps, no dead cliffs).
    for (int pass = 0; pass < 64; ++pass) {
        bool changed = false;
        for (int z = 0; z < m.h; ++z) {
            for (int x = 0; x < m.w; ++x) {
                int lo = m.level[m.idx(x, z)];
                if (x > 0)        lo = std::min(lo, m.level[m.idx(x - 1, z)]);
                if (x < m.w - 1)  lo = std::min(lo, m.level[m.idx(x + 1, z)]);
                if (z > 0)        lo = std::min(lo, m.level[m.idx(x, z - 1)]);
                if (z < m.h - 1)  lo = std::min(lo, m.level[m.idx(x, z + 1)]);
                if (m.level[m.idx(x, z)] > lo + 1) {
                    m.level[m.idx(x, z)] = lo + 1;
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }

    // A few obstacle rocks for variety.
    const int rocks[][2] = {{cx + 6, cz + 2}, {cx + 6, cz + 3}, {cx - 7, cz - 4},
                            {cx + 3, cz - 9}, {cx - 9, cz + 5}, {cx + 10, cz - 3}};
    for (const auto& r : rocks)
        if (m.in_bounds(r[0], r[1])) m.blocked[m.idx(r[0], r[1])] = 1;

    return m;
}

}  // namespace mid
