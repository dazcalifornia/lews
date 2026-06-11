#pragma once

#include "render/shader.hpp"

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

#include <cstddef>

namespace lews {

// ---------------------------------------------------------------------------
// HUD: 2D textured quads in normalized device coords.
// ---------------------------------------------------------------------------
//
// One shader handles both solid-color and texture-tinted quads, driven by
// an `u_use_tex` uniform. Geometry is uploaded per-quad (4 verts) because
// the volume is tiny (<20 quads per frame) and the simpler code is worth
// the cost.
//
// Coordinate space convention for the helpers below: pixel coords with
// origin at the *top-left* of the framebuffer, x to the right, y down.
// Converted to NDC inside the helpers.

inline const char* kHudVertSrc = R"GLSL(
#version 410 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
out vec2 v_uv;
out vec4 v_color;
void main() {
    v_uv = a_uv;
    v_color = a_color;
    gl_Position = vec4(a_pos, 0.0, 1.0);
}
)GLSL";

inline const char* kHudFragSrc = R"GLSL(
#version 410 core
in vec2 v_uv;
in vec4 v_color;
uniform sampler2D u_tex;
uniform int u_use_tex;
out vec4 frag_color;
void main() {
    vec4 c = v_color;
    if (u_use_tex == 1) {
        vec4 tex = texture(u_tex, v_uv);
        c.rgb *= tex.rgb;
        c.a *= tex.a;
    }
    frag_color = c;
}
)GLSL";

struct HudVertex {
    glm::vec2 pos;     // NDC
    glm::vec2 uv;
    glm::vec4 color;
};

struct Hud {
    Shader shader;
    GLuint vao = 0;
    GLuint vbo = 0;
    int    fb_w = 1;
    int    fb_h = 1;
};

inline void hud_init(Hud& h) {
    h.shader.build(kHudVertSrc, kHudFragSrc);
    h.shader.use();
    h.shader.set_int("u_tex", 0);  // bind sampler to texture unit 0

    glGenVertexArrays(1, &h.vao);
    glGenBuffers(1, &h.vbo);
    glBindVertexArray(h.vao);
    glBindBuffer(GL_ARRAY_BUFFER, h.vbo);
    glBufferData(GL_ARRAY_BUFFER, 4 * sizeof(HudVertex), nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(HudVertex),
                          reinterpret_cast<void*>(offsetof(HudVertex, pos)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(HudVertex),
                          reinterpret_cast<void*>(offsetof(HudVertex, uv)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(HudVertex),
                          reinterpret_cast<void*>(offsetof(HudVertex, color)));
    glBindVertexArray(0);
}

inline void hud_shutdown(Hud& h) {
    if (h.vao) glDeleteVertexArrays(1, &h.vao);
    if (h.vbo) glDeleteBuffers(1, &h.vbo);
    h.shader.destroy();
    h.vao = 0;
    h.vbo = 0;
}

// Convert a top-left pixel rect to four NDC quad corners (CCW from bot-left).
inline void hud_pixel_rect_to_ndc(float px, float py, float pw, float ph,
                                  int fb_w, int fb_h,
                                  glm::vec2 out[4]) {
    const float x0 = (px / fb_w) * 2.0f - 1.0f;
    const float x1 = ((px + pw) / fb_w) * 2.0f - 1.0f;
    const float y1 = 1.0f - (py / fb_h) * 2.0f;
    const float y0 = 1.0f - ((py + ph) / fb_h) * 2.0f;
    out[0] = {x0, y0};  // bottom-left
    out[1] = {x1, y0};  // bottom-right
    out[2] = {x1, y1};  // top-right
    out[3] = {x0, y1};  // top-left
}

// Setup state expected by the helpers below. Call once per frame before any
// hud_draw_* calls. Disables depth/cull and enables blending.
inline void hud_begin(Hud& h, int fb_w, int fb_h, GLuint atlas) {
    h.fb_w = fb_w;
    h.fb_h = fb_h;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    h.shader.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glBindVertexArray(h.vao);
}

inline void hud_end(Hud& /*h*/) {
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}

// Solid-colored rectangle.
inline void hud_fill(Hud& h, float px, float py, float pw, float ph,
                     glm::vec4 color) {
    glm::vec2 corners[4];
    hud_pixel_rect_to_ndc(px, py, pw, ph, h.fb_w, h.fb_h, corners);
    HudVertex verts[4] = {
        {corners[0], {0,0}, color},
        {corners[1], {1,0}, color},
        {corners[2], {1,1}, color},
        {corners[3], {0,1}, color},
    };
    h.shader.set_int("u_use_tex", 0);
    glBindBuffer(GL_ARRAY_BUFFER, h.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
}

// Textured rectangle. `uv_rect` is {u0, v0, u1, v1} into the atlas.
inline void hud_textured(Hud& h, float px, float py, float pw, float ph,
                         glm::vec4 uv_rect, glm::vec4 tint = {1,1,1,1}) {
    glm::vec2 corners[4];
    hud_pixel_rect_to_ndc(px, py, pw, ph, h.fb_w, h.fb_h, corners);
    HudVertex verts[4] = {
        {corners[0], {uv_rect.x, uv_rect.y}, tint},
        {corners[1], {uv_rect.z, uv_rect.y}, tint},
        {corners[2], {uv_rect.z, uv_rect.w}, tint},
        {corners[3], {uv_rect.x, uv_rect.w}, tint},
    };
    h.shader.set_int("u_use_tex", 1);
    glBindBuffer(GL_ARRAY_BUFFER, h.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
}

}
