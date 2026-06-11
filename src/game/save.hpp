#pragma once

#include "core/types.hpp"
#include "game/camera.hpp"   // Camera
#include "game/player.hpp"   // Player, Hotbar
#include "world/world.hpp"   // ChunkKey, ChunkEdits, ChunkKeyHash

#include <fstream>
#include <string>
#include <type_traits>
#include <unordered_map>

namespace lews {

// ---------------------------------------------------------------------------
// Save / load
// ---------------------------------------------------------------------------
// The world is deterministic given its seed, so a save is just: the seed, the
// player's state, and the *edits* (blocks the player changed) layered on top.
// Loading regenerates untouched terrain and re-applies the edits — tiny files
// regardless of how far you've explored.
//
// Camera/Player/Hotbar are trivially copyable, so they're written as raw bytes;
// the edit map is written field by field. Format is little-endian host bytes —
// fine for a local save (LEWS_TODO: endianness if saves ever move between
// machines).

struct SaveState {
    int seed = 1337;
    Camera camera;
    Player player;
    Hotbar hotbar;
    bool fly_mode = true;
    std::unordered_map<ChunkKey, ChunkEdits, ChunkKeyHash> edits;
};

static_assert(std::is_trivially_copyable<Camera>::value, "Camera must be POD to save");
static_assert(std::is_trivially_copyable<Player>::value, "Player must be POD to save");
static_assert(std::is_trivially_copyable<Hotbar>::value, "Hotbar must be POD to save");

namespace detail {
template <class T>
void save_write(std::ostream& o, const T& v) {
    o.write(reinterpret_cast<const char*>(&v), sizeof(T));
}
template <class T>
bool save_read(std::istream& i, T& v) {
    return static_cast<bool>(i.read(reinterpret_cast<char*>(&v), sizeof(T)));
}
}  // namespace detail

inline bool save_game(const std::string& path, const SaveState& s) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;

    const char magic[4] = {'L', 'E', 'W', 'S'};
    f.write(magic, 4);
    detail::save_write(f, static_cast<u32>(1));  // version
    detail::save_write(f, static_cast<i32>(s.seed));
    detail::save_write(f, s.camera);
    detail::save_write(f, s.player);
    detail::save_write(f, s.hotbar);
    detail::save_write(f, static_cast<u8>(s.fly_mode ? 1 : 0));

    detail::save_write(f, static_cast<u32>(s.edits.size()));
    for (const auto& [key, cells] : s.edits) {
        detail::save_write(f, static_cast<i32>(key.cx));
        detail::save_write(f, static_cast<i32>(key.cz));
        detail::save_write(f, static_cast<u32>(cells.size()));
        for (const auto& [idx, type] : cells) {
            detail::save_write(f, static_cast<i32>(idx));
            detail::save_write(f, static_cast<u8>(type));
        }
    }
    return static_cast<bool>(f);
}

inline bool load_game(const std::string& path, SaveState& s) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;

    char magic[4];
    if (!f.read(magic, 4)) return false;
    if (magic[0] != 'L' || magic[1] != 'E' || magic[2] != 'W' || magic[3] != 'S') return false;

    u32 version = 0;
    if (!detail::save_read(f, version) || version != 1) return false;

    i32 seed = 0;
    if (!detail::save_read(f, seed)) return false;
    s.seed = seed;
    if (!detail::save_read(f, s.camera)) return false;
    if (!detail::save_read(f, s.player)) return false;
    if (!detail::save_read(f, s.hotbar)) return false;
    u8 fly = 0;
    if (!detail::save_read(f, fly)) return false;
    s.fly_mode = fly != 0;

    u32 nchunks = 0;
    if (!detail::save_read(f, nchunks)) return false;
    s.edits.clear();
    for (u32 c = 0; c < nchunks; ++c) {
        i32 cx = 0, cz = 0;
        u32 ncells = 0;
        if (!detail::save_read(f, cx) || !detail::save_read(f, cz) ||
            !detail::save_read(f, ncells)) return false;
        ChunkEdits cells;
        for (u32 k = 0; k < ncells; ++k) {
            i32 idx = 0;
            u8 type = 0;
            if (!detail::save_read(f, idx) || !detail::save_read(f, type)) return false;
            cells[idx] = type;
        }
        s.edits[{cx, cz}] = std::move(cells);
    }
    return true;
}

}  // namespace lews
