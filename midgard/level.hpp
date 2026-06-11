#pragma once

#include "tilemap.hpp"

#include <glm/glm.hpp>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace mid {

// ---------------------------------------------------------------------------
// Levels (data-driven maps + warp portals)
// ---------------------------------------------------------------------------
//
// A level is a plain-text file under assets/maps/<name>.map. Format (keywords
// at line starts; '#' starts a comment line):
//
//   name   <id>
//   size   <W> <H>            (must come before the grids)
//   tile   <world units>
//   step   <height per level>
//   spawn  <tx> <tz>          (default entry tile)
//   tiles                     (then H rows of W chars; each char '0'..'9' = height)
//   blocked                   (then H rows of W chars; '#' = wall, else open)
//   portal <tx> <tz> <targetMap> <destTx> <destTz>
//   monster <tx> <tz>
//
// Rows are z (top = z 0); columns are x. Edit a .map file and re-run (or warp
// back) to see changes — this is the level-design pipeline.

struct Portal {
    int tx = 0, tz = 0;       // tile this portal sits on
    std::string target;       // map to warp to
    int dest_x = 0, dest_z = 0;  // arrival tile in the target map
};

struct Level {
    std::string name;
    TileMap map;
    glm::ivec2 spawn{0, 0};
    std::vector<Portal> portals;
    std::vector<glm::ivec2> monsters;
};

inline std::string level_path(const std::string& name) {
    return std::string(LEWS_ASSET_DIR) + "/maps/" + name + ".map";
}

inline bool load_level(const std::string& path, Level& out) {
    std::ifstream f(path);
    if (!f) return false;

    std::vector<std::string> lines;
    std::string ln;
    while (std::getline(f, ln)) lines.push_back(ln);

    out = Level{};
    int W = 0, H = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::istringstream ss(lines[i]);
        std::string key;
        ss >> key;
        if (key.empty() || key[0] == '#') continue;

        if (key == "name") {
            ss >> out.name;
        } else if (key == "size") {
            ss >> W >> H;
            out.map.w = W;
            out.map.h = H;
            out.map.level.assign(static_cast<std::size_t>(W) * H, 0);
            out.map.blocked.assign(static_cast<std::size_t>(W) * H, 0);
        } else if (key == "tile") {
            ss >> out.map.tile;
        } else if (key == "step") {
            ss >> out.map.step;
        } else if (key == "spawn") {
            ss >> out.spawn.x >> out.spawn.y;
        } else if (key == "tiles") {
            for (int r = 0; r < H && i + 1 < lines.size(); ++r) {
                const std::string& row = lines[++i];
                for (int c = 0; c < W && c < static_cast<int>(row.size()); ++c) {
                    const char ch = row[c];
                    out.map.level[r * W + c] = (ch >= '0' && ch <= '9') ? ch - '0' : 0;
                }
            }
        } else if (key == "blocked") {
            for (int r = 0; r < H && i + 1 < lines.size(); ++r) {
                const std::string& row = lines[++i];
                for (int c = 0; c < W && c < static_cast<int>(row.size()); ++c) {
                    out.map.blocked[r * W + c] = (row[c] == '#') ? 1 : 0;
                }
            }
        } else if (key == "portal") {
            Portal p;
            ss >> p.tx >> p.tz >> p.target >> p.dest_x >> p.dest_z;
            out.portals.push_back(p);
        } else if (key == "monster") {
            glm::ivec2 mp;
            ss >> mp.x >> mp.y;
            out.monsters.push_back(mp);
        }
    }
    return out.map.w > 0 && out.map.h > 0;
}

}  // namespace mid
