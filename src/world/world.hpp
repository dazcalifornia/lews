#pragma once

#include "core/thread_pool.hpp"
#include "render/gfx.hpp"
#include "render/mesh.hpp"
#include "FastNoiseLite.h"

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <unordered_map>
#include <vector>

namespace lews {

// ---------------------------------------------------------------------------
// Chunk
// ---------------------------------------------------------------------------
//
// A chunk is a fixed-size 3D grid of voxels with a GPU mesh hung off of it.
// 16x16x16 is the canonical "voxel chunk" size: small enough that meshing
// is cheap, big enough that the bookkeeping isn't dominant.
//
// Coordinate systems in play:
//   * voxel-local : within a single chunk, [0..CHUNK_W) etc.
//   * chunk coord : which chunk on the world grid, (cx, cz)
//   * world space : voxel position in the world = cx*CHUNK_W + x  (for x)
//
// In M5 we don't have vertical chunks, so y is always voxel-local.

constexpr int CHUNK_W = 16;
constexpr int CHUNK_H = 64;   // taller column so heightmap has more to vary over
constexpr int CHUNK_D = 16;
constexpr int CHUNK_VOL = CHUNK_W * CHUNK_H * CHUNK_D;

struct Chunk {
    int cx = 0;
    int cz = 0;
    std::vector<std::uint8_t> voxels;  // size = CHUNK_VOL; empty until generated
    Mesh mesh;                         // RAII GPU buffers; frees itself on unload
    // -1 = no mesh. 0 = full-res. 1 = half-res (LOD1, samples every 2nd voxel).
    // If this differs from the chunk's *target* LOD, it needs re-meshing.
    int built_lod = -1;
};

inline int v_idx(int x, int y, int z) {
    return x + CHUNK_W * (z + CHUNK_D * y);
}

struct ChunkKey {
    int cx, cz;
    bool operator==(const ChunkKey& o) const { return cx == o.cx && cz == o.cz; }
};

struct ChunkKeyHash {
    std::size_t operator()(const ChunkKey& k) const {
        // Two-prime mix. Cheap, scatters reasonably for sparse coordinates.
        auto a = static_cast<std::size_t>(static_cast<std::uint32_t>(k.cx));
        auto b = static_cast<std::size_t>(static_cast<std::uint32_t>(k.cz));
        return a * 73856093u ^ b * 19349663u;
    }
};

// Per-chunk edits: local voxel index (v_idx) -> block type. These are the
// player's changes layered on top of the deterministic generator — they
// survive chunk unload/reload (re-applied after generation) and are exactly
// what save/load persists.
using ChunkEdits = std::unordered_map<int, std::uint8_t>;

// World now stores chunks sparsely, keyed by chunk coord. References to
// values in unordered_map are stable across insertions (only erasures
// invalidate the erased element), so neighbor pointers from at() are safe
// to hold for the lifetime of one frame.
struct World {
    std::unordered_map<ChunkKey, Chunk, ChunkKeyHash> chunks;
    std::unordered_map<ChunkKey, ChunkEdits, ChunkKeyHash> edits;

    Chunk* at(int cx, int cz) {
        auto it = chunks.find({cx, cz});
        return it == chunks.end() ? nullptr : &it->second;
    }
    const Chunk* at(int cx, int cz) const {
        auto it = chunks.find({cx, cz});
        return it == chunks.end() ? nullptr : &it->second;
    }
};

// Floor-divide a world coord onto the chunk grid. Plain integer division
// rounds toward zero, which puts (-1, ?, ?) in chunk 0 instead of chunk -1.
inline int world_to_chunk(int wx, int chunk_size) {
    return (wx >= 0) ? (wx / chunk_size) : -(((-wx - 1) / chunk_size) + 1);
}

// Query by absolute world voxel coords. For collision tests, where we don't
// have a starting chunk reference. Returns false for any coord outside the
// world's vertical range or in an unloaded chunk.
inline bool is_world_block_solid(const World& w, int wx, int wy, int wz) {
    if (wy < 0 || wy >= CHUNK_H) return false;
    const int cx = world_to_chunk(wx, CHUNK_W);
    const int cz = world_to_chunk(wz, CHUNK_D);
    const int lx = wx - cx * CHUNK_W;
    const int lz = wz - cz * CHUNK_D;
    const Chunk* c = w.at(cx, cz);
    if (!c || c->voxels.empty()) return false;
    return c->voxels[v_idx(lx, wy, lz)] != 0;
}

// Write a block. Marks the owning chunk's mesh as stale, plus any cardinal
// neighbor chunk if the change is on a shared boundary (otherwise the
// neighbor would keep its old wall face that should now be air, or vice
// versa). Streaming picks the dirtied chunks up and re-meshes them.
inline void set_world_block(World& w, int wx, int wy, int wz, std::uint8_t type) {
    if (wy < 0 || wy >= CHUNK_H) return;
    const int cx = world_to_chunk(wx, CHUNK_W);
    const int cz = world_to_chunk(wz, CHUNK_D);
    const int lx = wx - cx * CHUNK_W;
    const int lz = wz - cz * CHUNK_D;

    Chunk* c = w.at(cx, cz);
    if (!c || c->voxels.empty()) return;
    const int idx = v_idx(lx, wy, lz);
    c->voxels[idx] = type;
    c->built_lod = -1;

    // Record the edit so it persists across unload/reload and can be saved.
    w.edits[{cx, cz}][idx] = type;

    auto dirty = [&](int ncx, int ncz) {
        if (Chunk* n = w.at(ncx, ncz)) n->built_lod = -1;
    };
    if (lx == 0)             dirty(cx - 1, cz);
    if (lx == CHUNK_W - 1)   dirty(cx + 1, cz);
    if (lz == 0)             dirty(cx,     cz - 1);
    if (lz == CHUNK_D - 1)   dirty(cx,     cz + 1);
}

// World-aware solid query. Handles a coord crossing one chunk boundary in x
// or z (which is all we need for neighbor-of-a-voxel lookups). Out of world
// or out of chunk vertical range counts as air.
inline bool is_world_solid(const World& w, int cx, int cz, int x, int y, int z) {
    if (y < 0 || y >= CHUNK_H) return false;

    if (x < 0)               { x += CHUNK_W; --cx; }
    else if (x >= CHUNK_W)   { x -= CHUNK_W; ++cx; }
    if (z < 0)               { z += CHUNK_D; --cz; }
    else if (z >= CHUNK_D)   { z -= CHUNK_D; ++cz; }

    const Chunk* c = w.at(cx, cz);
    if (!c) return false;
    return c->voxels[v_idx(x, y, z)] != 0;
}

// ---------------------------------------------------------------------------
// Generation
// ---------------------------------------------------------------------------
//
// Three noise sources stacked:
//
//   heightmap : 2D FBM. Sum of 5 octaves of OpenSimplex2 at increasing
//               frequency. Gives terrain shape that has features at multiple
//               scales (broad hills with fine-grained bumps on top).
//
//   amplitude : 2D, very low frequency. Controls how strongly the heightmap
//               is scaled in this region. Result: some areas are nearly
//               flat plains and others are jagged mountains, instead of
//               uniformly-bumpy terrain everywhere.
//
//   cave      : 3D FBM. Sampled at every underground voxel; values above a
//               threshold are carved out. Gives blob-shaped caves and the
//               occasional overhang. The mesher handles overhangs for free
//               because it's a true 3D mesh.
//
// Heightmap and amplitude are sampled at world (x,z) so chunks stitch
// together; cave noise at world (x,y,z) so caves cross chunk boundaries.

struct WorldGen {
    FastNoiseLite heightmap;
    FastNoiseLite amplitude;
    FastNoiseLite cave;

    explicit WorldGen(int seed) {
        heightmap.SetSeed(seed);
        heightmap.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        heightmap.SetFrequency(0.012f);
        heightmap.SetFractalType(FastNoiseLite::FractalType_FBm);
        heightmap.SetFractalOctaves(5);
        heightmap.SetFractalLacunarity(2.0f);
        heightmap.SetFractalGain(0.5f);

        amplitude.SetSeed(seed + 1);
        amplitude.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        amplitude.SetFrequency(0.004f);

        cave.SetSeed(seed + 2);
        cave.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        cave.SetFrequency(0.045f);
        cave.SetFractalType(FastNoiseLite::FractalType_FBm);
        cave.SetFractalOctaves(2);
    }
};

// Deterministic 32-bit hash of integer coords (xxHash-style mix). We use it
// for things that need to look random but stay stable across reloads — tree
// placement, trunk height variation, etc.
inline std::uint32_t int_hash2(int wx, int wz) {
    std::uint32_t a = static_cast<std::uint32_t>(wx) * 374761393u;
    std::uint32_t b = static_cast<std::uint32_t>(wz) * 668265263u;
    std::uint32_t h = a ^ (b + 0x9E3779B9u + (a << 6) + (a >> 2));
    h ^= h >> 13;
    h *= 1274126177u;
    h ^= h >> 16;
    return h;
}

inline void generate_chunk(Chunk& c, WorldGen& gen) {
    c.voxels.assign(CHUNK_VOL, 0);

    // Pass 1: heightmap fill. Remember the surface height per column so the
    // cave pass can avoid carving through the surface.
    int surface[CHUNK_W * CHUNK_D];

    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            const float wx = static_cast<float>(c.cx * CHUNK_W + x);
            const float wz = static_cast<float>(c.cz * CHUNK_D + z);

            // Amplitude in [0,1], biased low (a*a) so most of the world is
            // mild and the rare high-amplitude regions stand out.
            const float a_raw = gen.amplitude.GetNoise(wx, wz);
            const float a = (a_raw + 1.0f) * 0.5f;
            const float amp = 4.0f + a * a * 28.0f;   // ~4..32 blocks of swing

            const float h_n = gen.heightmap.GetNoise(wx, wz);  // ~[-1, 1]
            int h = (CHUNK_H / 4) + static_cast<int>(h_n * amp);
            if (h < 2)             h = 2;
            if (h > CHUNK_H - 2)   h = CHUNK_H - 2;

            surface[x + CHUNK_W * z] = h;

            for (int y = 0; y <= h; ++y) {
                std::uint8_t type;
                if (y == h)         type = 1; // grass
                else if (y > h - 3) type = 2; // dirt
                else                type = 3; // stone
                c.voxels[v_idx(x, y, z)] = type;
            }
        }
    }

    // Pass 2: carve caves. Skip y=0 (keep a floor) and skip voxels within 3
    // of the surface (don't break the dirt/grass cap).
    for (int y = 1; y < CHUNK_H - 1; ++y) {
        for (int z = 0; z < CHUNK_D; ++z) {
            for (int x = 0; x < CHUNK_W; ++x) {
                if (c.voxels[v_idx(x, y, z)] == 0) continue;
                const int h = surface[x + CHUNK_W * z];
                if (y > h - 3) continue;

                const float wx = static_cast<float>(c.cx * CHUNK_W + x);
                const float wz = static_cast<float>(c.cz * CHUNK_D + z);
                const float wy = static_cast<float>(y);
                const float d = gen.cave.GetNoise(wx, wy, wz);  // ~[-1, 1]
                if (d > 0.25f) {
                    c.voxels[v_idx(x, y, z)] = 0;
                }
            }
        }
    }

    // Pass 3: trees. Each chunk-local (x,z) decides whether to grow a tree
    // based on a hash of its *world* coords (so adjacent chunks see the same
    // tree pattern across their shared boundary). The 3x3 canopy is kept
    // inside the chunk by restricting x,z to [2..W-3].
    //
    // Trees only land on grass tops that aren't already covered (e.g., not on
    // a sand strip, not where a cave broke through).
    for (int z = 2; z < CHUNK_D - 2; ++z) {
        for (int x = 2; x < CHUNK_W - 2; ++x) {
            const int wx = c.cx * CHUNK_W + x;
            const int wz = c.cz * CHUNK_D + z;
            const std::uint32_t h32 = int_hash2(wx, wz);
            if ((h32 % 96u) != 0) continue;  // ~1% chance per column

            const int h = surface[x + CHUNK_W * z];
            if (h <= 1 || c.voxels[v_idx(x, h, z)] != 1) continue;  // need grass top

            const int trunk_h = 4 + static_cast<int>((h32 >> 5) & 1u);  // 4 or 5
            if (h + trunk_h + 2 >= CHUNK_H) continue;  // must fit canopy

            // Trunk.
            for (int dy = 1; dy <= trunk_h; ++dy) {
                c.voxels[v_idx(x, h + dy, z)] = 5;  // log
            }
            // Spheroidal canopy: place a leaf wherever a 5x5x4 ellipsoid
            // around the top of the trunk is inside the radius. Don't
            // overwrite logs (the trunk passes through it) or solid blocks.
            const int cy_center = h + trunk_h;
            for (int dy = -1; dy <= 2; ++dy) {
                for (int dz = -2; dz <= 2; ++dz) {
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int dist2 = dx*dx + dz*dz + dy*dy*2;
                        if (dist2 > 7) continue;
                        const int wy_l = cy_center + dy;
                        const int rx = x + dx;
                        const int rz = z + dz;
                        if (wy_l < 0 || wy_l >= CHUNK_H) continue;
                        if (c.voxels[v_idx(rx, wy_l, rz)] == 0) {
                            c.voxels[v_idx(rx, wy_l, rz)] = 7;  // leaves
                        }
                    }
                }
            }
        }
    }
}


// ---------------------------------------------------------------------------
// Mesh generation
// ---------------------------------------------------------------------------

// Atlas layout: a horizontal strip of ATLAS_TILES square tiles. The tile
// index is the column. Keep in sync with create_atlas() in main.cpp.
//   0 stone   1 dirt   2 grass top   3 grass side
//   4 sand    5 log top   6 log side   7 planks   8 leaves
constexpr int ATLAS_TILES = 9;

// Pick which tile to draw on face `f` of a voxel of type `type`.
// `f` ordering matches kFaceNormal below: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z.
inline int tile_for(std::uint8_t type, int f) {
    switch (type) {
        case 1: // grass
            if (f == 2) return 2;
            if (f == 3) return 1;
            return 3;
        case 2: return 1;                       // dirt
        case 3: return 0;                       // stone
        case 4: return 4;                       // sand
        case 5:                                 // log: top/bottom = rings, sides = grain
            return (f == 2 || f == 3) ? 5 : 6;
        case 6: return 7;                       // planks
        case 7: return 8;                       // leaves
        default: return 0;
    }
}

// Mining hardness in seconds-at-full-progress to break by hand.
inline float block_hardness(std::uint8_t type) {
    switch (type) {
        case 1: return 0.6f;   // grass
        case 2: return 0.5f;   // dirt
        case 3: return 1.5f;   // stone
        case 4: return 0.5f;   // sand
        case 5: return 2.0f;   // log
        case 6: return 2.0f;   // planks
        case 7: return 0.2f;   // leaves
        default: return 1.0f;
    }
}

inline const glm::ivec3 kFaceNormal[6] = {
    { 1, 0, 0}, {-1, 0, 0},
    { 0, 1, 0}, { 0,-1, 0},
    { 0, 0, 1}, { 0, 0,-1},
};

// 4 corners per face, voxel-local [0,1]^3, CCW from outside.
inline const glm::vec3 kFaceVerts[6][4] = {
    {{1,0,0},{1,1,0},{1,1,1},{1,0,1}},
    {{0,0,1},{0,1,1},{0,1,0},{0,0,0}},
    {{0,1,0},{0,1,1},{1,1,1},{1,1,0}},
    {{0,0,0},{1,0,0},{1,0,1},{0,0,1}},
    {{0,0,1},{1,0,1},{1,1,1},{0,1,1}},
    {{1,0,0},{0,0,0},{0,1,0},{1,1,0}},
};

// Subtle baked face bias on top of real lighting. With diffuse + ambient
// doing the heavy lifting, we don't need a strong fake-AO contrast here.
inline const float kFaceShade[6] = {
    0.95f, 0.95f,
    1.00f, 0.70f,
    0.90f, 0.90f,
};

// Per-corner UV in tile-local [0,1] space. Derived from the corner's voxel
// coords, dropping the axis perpendicular to the face. ±X faces use (z,y);
// ±Y faces use (x,z); ±Z faces use (x,y). v grows upward in world space,
// which matches OpenGL's t-axis once we treat row 0 of the atlas as the
// bottom of the tile (see create_atlas).
inline glm::vec2 face_uv_local(int f, int corner) {
    const glm::vec3& c = kFaceVerts[f][corner];
    if (f < 2) return {c.z, c.y};
    if (f < 4) return {c.x, c.z};
    return {c.x, c.y};
}

// For each solid voxel, emit any face whose neighbor (across chunk boundaries
// too, via the World) is air. Vertex positions are chunk-local; the per-chunk
// model matrix in main() translates each chunk into world space at draw time.
// Build a mesh for chunk `c`.
//   stride == 1 -> full resolution (every voxel considered, faces are 1x1).
//   stride == 2 -> half resolution. We sample voxels at indices (xi*2, yi*2,
//                  zi*2) and emit 2x2 faces. Triangle count drops ~8x. Looks
//                  blocky compared to LOD0, which is the whole point.
//
// Neighbor solidity is always queried in *full-res world coords*. That makes
// inter-chunk seams within the same LOD level Just Work; LOD0/LOD1 boundaries
// still mismatch geometrically (one side has 1-block faces, the other has
// 2-block faces) but we don't get giant gaps.
inline void build_chunk_mesh(const Chunk& c, const World& world,
                             std::vector<Vertex>& out_verts,
                             std::vector<GLuint>& out_indices,
                             int stride) {
    out_verts.clear();
    out_indices.clear();
    const float tile_w = 1.0f / static_cast<float>(ATLAS_TILES);
    const float face_size = static_cast<float>(stride);

    for (int y = 0; y < CHUNK_H; y += stride) {
        for (int z = 0; z < CHUNK_D; z += stride) {
            for (int x = 0; x < CHUNK_W; x += stride) {
                const std::uint8_t type = c.voxels[v_idx(x, y, z)];
                if (type == 0) continue;

                for (int f = 0; f < 6; ++f) {
                    const glm::ivec3& n = kFaceNormal[f];
                    if (is_world_solid(world, c.cx, c.cz,
                                       x + n.x * stride,
                                       y + n.y * stride,
                                       z + n.z * stride)) {
                        continue;
                    }

                    const float shade = kFaceShade[f];
                    const int tile = tile_for(type, f);
                    const glm::vec3 normal(kFaceNormal[f]);
                    const GLuint base = static_cast<GLuint>(out_verts.size());
                    const glm::vec3 origin(x, y, z);

                    for (int v = 0; v < 4; ++v) {
                        const glm::vec2 local = face_uv_local(f, v);
                        const glm::vec2 atlas_uv(
                            (tile + local.x) * tile_w,
                            local.y);
                        out_verts.push_back({
                            origin + kFaceVerts[f][v] * face_size,
                            atlas_uv,
                            shade,
                            normal});
                    }
                    out_indices.push_back(base + 0);
                    out_indices.push_back(base + 1);
                    out_indices.push_back(base + 2);
                    out_indices.push_back(base + 0);
                    out_indices.push_back(base + 2);
                    out_indices.push_back(base + 3);
                }
            }
        }
    }
}

// Build a unit cube centered at the origin for the "held block" view.
// Uses the same atlas/UV/normal conventions as the world mesh.
inline void build_held_block_mesh(std::uint8_t type,
                                  std::vector<Vertex>& out_verts,
                                  std::vector<GLuint>& out_indices) {
    out_verts.clear();
    out_indices.clear();
    const float tile_w = 1.0f / static_cast<float>(ATLAS_TILES);

    for (int f = 0; f < 6; ++f) {
        const int tile = tile_for(type, f);
        const glm::vec3 normal(kFaceNormal[f]);
        const float shade = kFaceShade[f];
        const GLuint base = static_cast<GLuint>(out_verts.size());
        // Cube spans [-0.5, 0.5]^3 so the model rotates around its center.
        for (int v = 0; v < 4; ++v) {
            const glm::vec2 local = face_uv_local(f, v);
            const glm::vec2 atlas_uv((tile + local.x) * tile_w, local.y);
            out_verts.push_back({
                kFaceVerts[f][v] - glm::vec3(0.5f),
                atlas_uv,
                shade,
                normal});
        }
        out_indices.push_back(base + 0);
        out_indices.push_back(base + 1);
        out_indices.push_back(base + 2);
        out_indices.push_back(base + 0);
        out_indices.push_back(base + 2);
        out_indices.push_back(base + 3);
    }
}

// Chunk GPU upload/teardown now lives in Mesh (render/mesh.hpp): c.mesh.upload()
// uploads, and the Mesh destructor frees the buffers when a chunk is erased.

inline int target_lod_for(int distance, int lod0_radius) {
    return distance <= lod0_radius ? 0 : 1;
}

inline void destroy_world(World& w) {
    // Each Chunk's Mesh frees its GL handles on destruction.
    w.chunks.clear();
}

inline int chebyshev_dist(int dx, int dz) {
    return std::max(std::abs(dx), std::abs(dz));
}

// ---------------------------------------------------------------------------
// Streaming
// ---------------------------------------------------------------------------
//
// Each frame: bring the chunk population in line with the player's position.
//
//   gen_radius     chunks within this distance must have voxels.
//   render_radius  chunks within this distance get meshed (when all 4 of
//                  their cardinal neighbors are generated, so seam faces
//                  are correct).
//   unload_radius  chunks beyond this distance get freed.
//
// We cap work per frame so a fast-moving player doesn't lock the frame on
// chunk loading. Chunks pop into existence over a few frames instead.
//
// When a new chunk is generated, its 4 cardinal neighbors that were already
// meshed get their `meshed` flag cleared so they re-mesh next frame —
// otherwise they'd keep their wall faces pointing into what is now solid
// neighbor terrain.

struct StreamStats {
    int generated = 0;
    int meshed    = 0;
    int unloaded  = 0;
};

inline StreamStats stream_chunks(World& w, WorldGen& gen,
                                 int pcx, int pcz,
                                 int gen_radius,
                                 int render_radius,
                                 int lod0_radius,
                                 int unload_radius,
                                 int gen_budget,
                                 int mesh_budget,
                                 ThreadPool& pool) {
    StreamStats stats;

    // Phase 1: generate any missing chunks within gen_radius. Iterate in
    // expanding rings so nearby chunks load first.
    for (int r = 0; r <= gen_radius && stats.generated < gen_budget; ++r) {
        for (int dz = -r; dz <= r && stats.generated < gen_budget; ++dz) {
            for (int dx = -r; dx <= r && stats.generated < gen_budget; ++dx) {
                if (chebyshev_dist(dx, dz) != r) continue;  // only ring boundary
                const int cx = pcx + dx, cz = pcz + dz;
                if (w.at(cx, cz)) continue;

                Chunk fresh;
                fresh.cx = cx;
                fresh.cz = cz;
                generate_chunk(fresh, gen);
                // Re-apply any saved/edited blocks on top of the generated
                // terrain so player changes survive unload/reload.
                auto eit = w.edits.find({cx, cz});
                if (eit != w.edits.end()) {
                    for (const auto& [idx, type] : eit->second) {
                        fresh.voxels[idx] = type;
                    }
                }
                w.chunks.emplace(ChunkKey{cx, cz}, std::move(fresh));
                ++stats.generated;

                // Pre-existing neighbors had us as "air" at mesh time; force
                // them to re-mesh so the newly-shared border faces vanish.
                for (int f = 0; f < 4; ++f) {
                    static const int dxs[4] = { 1,-1, 0, 0};
                    static const int dzs[4] = { 0, 0, 1,-1};
                    Chunk* n = w.at(cx + dxs[f], cz + dzs[f]);
                    if (n && n->built_lod >= 0) n->built_lod = -1;
                }
            }
        }
    }

    // Phase 2: gather chunks within render_radius that need a (re)mesh (their
    // built_lod doesn't match the target LOD, and all 4 cardinal neighbors are
    // generated so seam faces are correct), build their meshes in parallel,
    // then upload sequentially on the calling thread.
    //
    // build_chunk_mesh is GL-free and only *reads* the World. During this phase
    // the main thread is blocked on the futures and mutates nothing, so the
    // workers' concurrent reads are safe. All GL (the uploads) stays here.
    // LEWS_TODO(renderer): make this fully async — overlap meshing across
    // frames rather than waiting each frame — once in-flight jobs are tracked
    // against chunk lifetime/edits (snapshot or epoch).
    struct MeshJob {
        Chunk* c;
        int target;
        int stride;
        std::vector<Vertex> verts;
        std::vector<GLuint> indices;
    };
    std::vector<MeshJob> jobs;
    jobs.reserve(static_cast<std::size_t>(mesh_budget));

    for (int r = 0; r <= render_radius && static_cast<int>(jobs.size()) < mesh_budget; ++r) {
        for (int dz = -r; dz <= r && static_cast<int>(jobs.size()) < mesh_budget; ++dz) {
            for (int dx = -r; dx <= r && static_cast<int>(jobs.size()) < mesh_budget; ++dx) {
                if (chebyshev_dist(dx, dz) != r) continue;
                const int cx = pcx + dx, cz = pcz + dz;
                Chunk* c = w.at(cx, cz);
                if (!c) continue;

                const int target = target_lod_for(r, lod0_radius);
                if (c->built_lod == target) continue;
                if (!w.at(cx - 1, cz) || !w.at(cx + 1, cz) ||
                    !w.at(cx, cz - 1) || !w.at(cx, cz + 1)) continue;

                const int stride = (target == 0) ? 1 : 2;
                jobs.push_back(MeshJob{c, target, stride, {}, {}});
            }
        }
    }

    if (!jobs.empty()) {
        std::vector<std::future<void>> futures;
        futures.reserve(jobs.size());
        for (std::size_t i = 0; i < jobs.size(); ++i) {
            MeshJob* j = &jobs[i];
            futures.push_back(pool.enqueue([j, &w]() {
                build_chunk_mesh(*j->c, w, j->verts, j->indices, j->stride);
            }));
        }
        for (auto& f : futures) f.get();

        for (auto& j : jobs) {
            j.c->mesh.upload(j.verts, j.indices);  // GL: main thread only
            j.c->built_lod = j.target;
            ++stats.meshed;
        }
    }

    // Phase 3: unload chunks beyond unload_radius. Free GL handles first.
    for (auto it = w.chunks.begin(); it != w.chunks.end(); ) {
        const int d = chebyshev_dist(it->second.cx - pcx, it->second.cz - pcz);
        if (d > unload_radius) {
            it = w.chunks.erase(it);  // Mesh dtor frees the chunk's GL buffers
            ++stats.unloaded;
        } else {
            ++it;
        }
    }

    return stats;
}

}
