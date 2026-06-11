#include "render/renderer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "core/log.hpp"
#include "render/frustum.hpp"
#include "render/hud.hpp"
#include "world/raycast.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lews {

namespace {

// The world/held GLSL now lives in assets/shaders/*.{vert,frag} and is loaded
// (and hot-reloaded) through the Assets registry. Only the procedural atlas is
// still built here in code.

// ---------------------------------------------------------------------------
// Procedural texture atlas
// ---------------------------------------------------------------------------
// Layout: a horizontal strip of 9 square tiles, 16x16 pixels each.
//   0 stone   1 dirt   2 grass top   3 grass side
//   4 sand    5 log top   6 log side   7 planks   8 leaves
//
// First row in the data is the BOTTOM of each tile so v = 0 samples row 0.
// Keep in sync with ATLAS_TILES and tile_for() in world.hpp.

constexpr int kTileSize = 16;
constexpr int kAtlasTiles = ATLAS_TILES;  // = 9
constexpr int kAtlasW = kTileSize * kAtlasTiles;
constexpr int kAtlasH = kTileSize;

inline std::uint8_t mix_noise(int px, int py, int a, int b) {
    return static_cast<std::uint8_t>((px * a + py * b) % 32);
}

GLuint create_atlas() {
    std::vector<std::uint8_t> pixels(kAtlasW * kAtlasH * 4, 0);

    auto put = [&](int tile, int px, int py, int r, int g, int b) {
        const int x = tile * kTileSize + px;
        const int y = py;
        const size_t i = (static_cast<size_t>(y) * kAtlasW + x) * 4;
        pixels[i + 0] = static_cast<std::uint8_t>(r);
        pixels[i + 1] = static_cast<std::uint8_t>(g);
        pixels[i + 2] = static_cast<std::uint8_t>(b);
        pixels[i + 3] = 255;
    };

    auto dirt_color = [](int px, int py, int& r, int& g, int& b) {
        const int n = (px * 11 + py * 7) % 30;
        r = 95 + n;
        g = 60 + ((px * 5 + py * 13) % 25);
        b = 35 + ((px * 3 + py * 11) % 15);
    };
    auto grass_color = [](int px, int py, int& r, int& g, int& b) {
        r = 50 + ((px * 7 + py * 11) % 30);
        g = 130 + ((px * 13 + py * 5) % 45);
        b = 40 + ((px * 3 + py * 7) % 20);
    };

    for (int py = 0; py < kTileSize; ++py) {
        for (int px = 0; px < kTileSize; ++px) {
            // tile 0: stone
            const int sn = mix_noise(px, py, 7, 13);
            put(0, px, py, 100 + sn, 100 + sn, 108 + sn);

            // tile 1: dirt
            int dr, dg, db;
            dirt_color(px, py, dr, dg, db);
            put(1, px, py, dr, dg, db);

            // tile 2: grass top
            int gr, gg, gb;
            grass_color(px, py, gr, gg, gb);
            put(2, px, py, gr, gg, gb);

            // tile 3: grass side: top 4 rows grass, rest dirt. Remember row 0
            // is the bottom of the tile, so "top" = high py.
            if (py >= kTileSize - 4) {
                grass_color(px, py, gr, gg, gb);
                put(3, px, py, gr, gg, gb);
            } else {
                dirt_color(px, py, dr, dg, db);
                put(3, px, py, dr, dg, db);
            }

            // tile 4: sand — pale yellow with grainy noise.
            {
                const int n = (px * 9 + py * 13) % 22;
                put(4, px, py, 215 + n / 3, 200 + n / 4, 130 + n / 3);
            }

            // tile 5: log top — concentric rings around the tile center.
            {
                const float cx = (kTileSize - 1) * 0.5f;
                const float cy = (kTileSize - 1) * 0.5f;
                const float dx = px - cx, dy = py - cy;
                const float r = std::sqrt(dx * dx + dy * dy);
                // Sharp rings every 2 pixels of radius.
                const bool ring = (static_cast<int>(r) % 2) == 0;
                if (ring) put(5, px, py, 130, 90, 50);
                else      put(5, px, py, 95,  65, 30);
            }

            // tile 6: log side — vertical brown grain.
            {
                const int n = (px * 17) % 30;
                const bool dark_col = (px % 4) == 0;
                int r = 110 + n / 3, g = 75 + n / 4, b = 40;
                if (dark_col) { r -= 20; g -= 15; b -= 8; }
                put(6, px, py, r, g, b);
            }

            // tile 7: planks — horizontal stripes with a vertical seam.
            {
                const bool stripe = ((py / 4) % 2) == 0;
                int r = stripe ? 175 : 150;
                int g = stripe ? 130 : 110;
                int b = stripe ? 75  : 60;
                if (px == 0 || px == 7) { r -= 30; g -= 25; b -= 15; }
                const int n = (px * 5 + py * 3) % 12;
                put(7, px, py, r + n, g + n, b + n);
            }

            // tile 8: leaves — darker green clumps with occasional bright
            // highlights. Pseudo-random pattern hashing px,py for variety.
            {
                const int h = (px * 31 + py * 17 + px * py * 3) & 0x7F;
                int r = 35 + (h & 0x1F);
                int g = 95 + ((h >> 2) & 0x3F);
                int b = 35 + (h & 0x1F);
                // A small fraction of pixels darker = "shadow" inside canopy.
                if ((h & 0x07) == 0) { r -= 18; g -= 28; b -= 18; }
                put(8, px, py, r, g, b);
            }
        }
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // NEAREST filtering keeps the Minecraft-style crisp pixels. Switch to
    // LINEAR if you ever want soft blurring instead.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // LEWS_TODO(metal): texture upload — replace with an MTLTexture + blit.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kAtlasW, kAtlasH, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

}  // namespace

bool Renderer::init() {
    atlas_tex_ = assets_.add_texture(create_atlas());

    // LEWS_TODO(metal): GLSL programs — port to MSL / MTLRenderPipelineState.
    // LEWS_ASSET_DIR is the absolute assets/ path baked in by CMake.
    const std::string dir = std::string(LEWS_ASSET_DIR) + "/shaders/";
    const ShaderHandle world_sh = assets_.load_shader(dir + "world.vert", dir + "world.frag");
    const ShaderHandle held_sh  = assets_.load_shader(dir + "held.vert",  dir + "held.frag");
    if (!world_sh.valid() || !held_sh.valid()) {
        log::error("renderer: shader load failed");
        return false;
    }
    world_mat_ = Material{world_sh, atlas_tex_};
    held_mat_  = Material{held_sh, atlas_tex_};

    // HUD setup (textured 2D quad pipeline; crosshair, hotbar, health).
    hud_init(hud_);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    return true;
}

void Renderer::shutdown() {
    assets_.shutdown();   // frees the atlas texture + shader programs
    held_mesh_.destroy();
    hud_shutdown(hud_);
}

Shader& Renderer::bind_material(const Material& m) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, assets_.texture(m.texture));
    Shader& s = assets_.shader(m.shader);
    s.use();
    return s;
}

void Renderer::draw(const RenderView& v) {
    // Pick up any edited shader files (cheap mtime poll). Edit a file in
    // assets/shaders/ and the change shows up next frame.
    assets_.reload_changed();

    const float aspect = v.fb_h > 0 ? static_cast<float>(v.fb_w) / v.fb_h : 1.0f;

    const glm::mat4 view_m = glm::lookAt(v.cam->pos, v.cam->pos + v.cam->forward(),
                                         glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 proj = glm::perspective(glm::radians(v.cam->fov_deg),
                                            aspect, 0.1f, 2000.0f);
    const glm::mat4 vp = proj * view_m;

    glClearColor(sky_color_.r, sky_color_.g, sky_color_.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const int pcx = static_cast<int>(std::floor(v.cam->pos.x / CHUNK_W));
    const int pcz = static_cast<int>(std::floor(v.cam->pos.z / CHUNK_D));

    draw_world(v, vp, pcx, pcz);
    draw_held_block(v, aspect);
    draw_hud(v);
}

void Renderer::draw_world(const RenderView& v, const glm::mat4& vp, int pcx, int pcz) {
    Shader& sh = bind_material(world_mat_);
    // Constants set per-frame so a hot-reloaded program is configured for free.
    sh.set_mat4("u_vp", vp);
    sh.set_int("u_atlas", 0);
    // Sun shines from above-and-to-the-side. Direction is "where the light
    // travels", so pointing down + slightly diagonal puts the bright side on
    // SW-facing slopes.
    sh.set_vec3("u_sun_dir", glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f)));
    sh.set_vec3("u_sun_color", glm::vec3(0.85f, 0.82f, 0.75f));
    sh.set_float("u_ambient", 0.35f);

    const Frustum frustum = Frustum::from_view_proj(vp);

    // Draw every meshed chunk that survives culling. The map iteration order is
    // arbitrary; for opaque geometry that doesn't matter.
    for (auto& [key, c] : v.world->chunks) {
        (void)key;
        if (c.built_lod < 0) continue;

        // Coarse radius reject (cheap) then an exact frustum test against the
        // chunk's world-space AABB — culls everything outside the view cone.
        if (chebyshev_dist(c.cx - pcx, c.cz - pcz) > v.render_radius) continue;
        const glm::vec3 mn(c.cx * CHUNK_W, 0.0f, c.cz * CHUNK_D);
        const glm::vec3 mx(mn.x + CHUNK_W, static_cast<float>(CHUNK_H), mn.z + CHUNK_D);
        if (!frustum.intersects_aabb(mn, mx)) continue;

        sh.set_vec3("u_chunk_origin", mn);
        c.mesh.draw();
    }
}

void Renderer::draw_held_block(const RenderView& v, float aspect) {
    // Rebuild and re-upload only when the selected slot changes.
    const std::uint8_t held_type = v.hotbar->current();
    if (held_type != 0 && held_type != held_uploaded_type_) {
        build_held_block_mesh(held_type, held_verts_, held_indices_);
        held_mesh_.upload(held_verts_, held_indices_);
        held_uploaded_type_ = held_type;
    }
    if (held_type != 0 && held_mesh_.index_count() > 0) {
        // Place a cube at view-space (0.55, -0.45, -1.1), scaled small and
        // rotated for a 3-faces-visible isometric vibe. The model already
        // bakes view, so we feed the bare projection.
        glm::mat4 m(1.0f);
        m = glm::translate(m, glm::vec3(0.55f, -0.45f, -1.1f));
        m = glm::rotate(m, glm::radians(-25.0f), glm::vec3(1, 0, 0));
        m = glm::rotate(m, glm::radians( 35.0f), glm::vec3(0, 1, 0));
        m = glm::scale(m, glm::vec3(0.35f));
        const glm::mat4 held_proj = glm::perspective(
            glm::radians(v.cam->fov_deg), aspect, 0.1f, 10.0f);
        const glm::mat4 mvp = held_proj * m;

        glClear(GL_DEPTH_BUFFER_BIT);  // make sure world doesn't occlude it
        Shader& sh = bind_material(held_mat_);
        sh.set_int("u_atlas", 0);
        sh.set_mat4("u_mvp", mvp);
        held_mesh_.draw();
    }
}

void Renderer::draw_hud(const RenderView& v) {
    const int fb_w = v.fb_w;
    const int fb_h = v.fb_h;
    const Hotbar& hotbar = *v.hotbar;
    const Player& player = *v.player;
    const MiningState& mining = *v.mining;

    hud_begin(hud_, fb_w, fb_h, assets_.texture(atlas_tex_));

    // Crosshair — two thin rectangles in the center.
    {
        const float cx = fb_w * 0.5f;
        const float cy = fb_h * 0.5f;
        const glm::vec4 white(1, 1, 1, 0.85f);
        hud_fill(hud_, cx - 9, cy - 1, 18, 2, white);
        hud_fill(hud_, cx - 1, cy - 9, 2, 18, white);
    }

    // Hotbar: 9 slots, 50px each + 4px gap, centered at the bottom.
    {
        const float slot_size = 50.0f;
        const float gap = 4.0f;
        const float total_w = 9 * slot_size + 8 * gap;
        const float start_x = (fb_w - total_w) * 0.5f;
        const float y = fb_h - slot_size - 20.0f;

        const float tile_w = 1.0f / static_cast<float>(ATLAS_TILES);

        for (int i = 0; i < 9; ++i) {
            const float x = start_x + i * (slot_size + gap);
            const bool selected = (i == hotbar.selected);

            // Slot background.
            const glm::vec4 bg = selected ? glm::vec4(0.95f, 0.95f, 0.95f, 0.85f)
                                          : glm::vec4(0.0f, 0.0f, 0.0f, 0.55f);
            hud_fill(hud_, x, y, slot_size, slot_size, bg);

            // Block icon (sample the appropriate atlas tile). Pick the most
            // "recognizable" face per type for the icon.
            const std::uint8_t t = hotbar.slots[i];
            if (t != 0) {
                int tile;
                switch (t) {
                    case 1: tile = 3; break;  // grass: show side
                    case 2: tile = 1; break;  // dirt
                    case 3: tile = 0; break;  // stone
                    case 4: tile = 4; break;  // sand
                    case 5: tile = 6; break;  // log side
                    case 6: tile = 7; break;  // planks
                    case 7: tile = 8; break;  // leaves
                    default: tile = 0;
                }
                const glm::vec4 uv(tile * tile_w, 0.0f,
                                   (tile + 1) * tile_w, 1.0f);
                const float pad = 6.0f;
                hud_textured(hud_, x + pad, y + pad,
                             slot_size - 2 * pad, slot_size - 2 * pad, uv);
            }
        }
    }

    // Health bar above the hotbar.
    {
        const float w = 200.0f, h = 14.0f;
        const float x = (fb_w - w) * 0.5f;
        const float y = fb_h - 50.0f - 20.0f - 20.0f - h;  // above hotbar
        const float frac = player.max_health > 0
            ? std::max(0.0f, player.health / player.max_health) : 0.0f;
        hud_fill(hud_, x, y, w, h, glm::vec4(0.0f, 0.0f, 0.0f, 0.6f));
        // Color fades from green -> yellow -> red as health drops.
        const glm::vec3 hc = (frac > 0.5f)
            ? glm::mix(glm::vec3(0.95f, 0.8f, 0.1f), glm::vec3(0.2f, 0.85f, 0.2f),
                       (frac - 0.5f) * 2.0f)
            : glm::mix(glm::vec3(0.9f, 0.15f, 0.15f),
                       glm::vec3(0.95f, 0.8f, 0.1f),
                       frac * 2.0f);
        hud_fill(hud_, x + 2, y + 2, (w - 4) * frac, h - 4,
                 glm::vec4(hc, 1.0f));
    }

    // Mining progress bar under the crosshair.
    if (mining.active) {
        constexpr float kReach = 6.0f;
        const RayHit current_hit = voxel_raycast(*v.world, v.cam->pos, v.cam->forward(), kReach);
        if (current_hit.hit && current_hit.block_pos == mining.target) {
            const int cx = world_to_chunk(mining.target.x, CHUNK_W);
            const int cz = world_to_chunk(mining.target.z, CHUNK_D);
            const Chunk* tc = v.world->at(cx, cz);
            if (tc && !tc->voxels.empty()) {
                const int lx = mining.target.x - cx * CHUNK_W;
                const int lz = mining.target.z - cz * CHUNK_D;
                const std::uint8_t t = tc->voxels[v_idx(lx, mining.target.y, lz)];
                if (t != 0) {
                    const float frac = std::min(
                        1.0f, mining.progress / block_hardness(t));
                    const float bw = 80.0f, bh = 6.0f;
                    const float bx = (fb_w - bw) * 0.5f;
                    const float by = fb_h * 0.5f + 18.0f;  // just below crosshair
                    hud_fill(hud_, bx, by, bw, bh,
                             glm::vec4(0.0f, 0.0f, 0.0f, 0.7f));
                    hud_fill(hud_, bx + 1, by + 1, (bw - 2) * frac, bh - 2,
                             glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
                }
            }
        }
    }

    hud_end(hud_);
}

}  // namespace lews
