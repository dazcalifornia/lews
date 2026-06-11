#pragma once

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

#include "render/assets.hpp"
#include "render/gfx.hpp"
#include "render/hud.hpp"
#include "render/material.hpp"
#include "render/mesh.hpp"
#include "render/shader.hpp"
#include "game/camera.hpp"
#include "game/components.hpp"  // MiningState
#include "game/player.hpp"      // Player, Hotbar
#include "world/world.hpp"      // World

#include <cstdint>
#include <vector>

namespace lews {

// ---------------------------------------------------------------------------
// RenderView
// ---------------------------------------------------------------------------
// Everything the Renderer needs to draw one frame, as plain pointers to the
// caller's data. The Renderer is decoupled from the ECS — the Engine fetches
// the player's components and hands them over here.
//
// LEWS_TODO(renderer): collapse these game types into a neutral render snapshot
// (positions, the selected block, health fraction) so render/ stops depending
// on game/.
struct RenderView {
    int fb_w = 1;
    int fb_h = 1;
    int render_radius = 32;          // coarse Chebyshev pre-cull (chunks)

    const Camera*      cam    = nullptr;
    const World*       world  = nullptr;
    const Hotbar*      hotbar = nullptr;
    const Player*      player = nullptr;
    const MiningState* mining = nullptr;
};

// ---------------------------------------------------------------------------
// Renderer
// ---------------------------------------------------------------------------
// Owns all GPU rendering state via the Assets registry (shaders + the atlas),
// plus the HUD and the GL device state. draw() runs the three passes — world
// chunks, the held block, the HUD — for one frame, and polls for hot-reloaded
// shaders.
//
// Requires a current GL context before init() and through shutdown().
class Renderer {
public:
    bool init();
    void shutdown();
    void draw(const RenderView& view);

    GLuint atlas() { return assets_.texture(atlas_tex_); }

private:
    Shader& bind_material(const Material& m);
    void draw_world(const RenderView& view, const glm::mat4& vp, int pcx, int pcz);
    void draw_held_block(const RenderView& view, float aspect);
    void draw_hud(const RenderView& view);

    Assets assets_;
    Material world_mat_;
    Material held_mat_;
    TextureHandle atlas_tex_;

    glm::vec3 sky_color_{0.55f, 0.75f, 0.95f};

    Hud hud_;

    // Held block: a Mesh rebuilt only when the selected slot changes.
    Mesh held_mesh_;
    std::uint8_t held_uploaded_type_ = 255;  // sentinel: force initial build
    std::vector<Vertex> held_verts_;
    std::vector<GLuint> held_indices_;
};

}  // namespace lews
