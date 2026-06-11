#include "app.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "core/clock.hpp"
#include "core/log.hpp"
#include "components.hpp"
#include "mesh_prims.hpp"
#include "pathfind.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

namespace mid {

namespace {

void on_glfw_error(int code, const char* desc) {
    lews::log::error("GLFW error %d: %s", code, desc);
}

void on_framebuffer_resize(GLFWwindow*, int w, int h) {
    glViewport(0, 0, w, h);
}

const glm::vec3 kLightDir = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));

constexpr float kAttackRange = 1.8f;     // how close to stand before hitting
constexpr float kAttackCooldown = 0.55f; // seconds between hits
constexpr float kAttackDamage = 12.0f;

// Green -> yellow -> red as health drops.
glm::vec3 hp_color(float f) {
    if (f > 0.5f)
        return glm::mix(glm::vec3(0.9f, 0.8f, 0.1f), glm::vec3(0.2f, 0.85f, 0.2f),
                        (f - 0.5f) * 2.0f);
    return glm::mix(glm::vec3(0.9f, 0.15f, 0.15f), glm::vec3(0.9f, 0.8f, 0.1f), f * 2.0f);
}

enum SkillType { SkillNone, SkillHeal, SkillBolt, SkillNova };
struct Skill {
    const char* name;
    float cost;
    float cd;
    glm::vec3 color;
    SkillType type;
    float power;
    float radius;
};
// Hotbar slots 1-8. Empty slots are SkillNone.
const Skill kSkills[8] = {
    {"Heal", 15.0f, 4.0f, {0.30f, 0.90f, 0.45f}, SkillHeal, 40.0f, 0.0f},
    {"Bolt", 10.0f, 0.8f, {0.95f, 0.55f, 0.15f}, SkillBolt, 25.0f, 0.0f},
    {"Nova", 25.0f, 6.0f, {0.55f, 0.40f, 0.95f}, SkillNova, 30.0f, 5.0f},
    {"", 0, 0, {0, 0, 0}, SkillNone, 0, 0},
    {"", 0, 0, {0, 0, 0}, SkillNone, 0, 0},
    {"", 0, 0, {0, 0, 0}, SkillNone, 0, 0},
    {"", 0, 0, {0, 0, 0}, SkillNone, 0, 0},
    {"", 0, 0, {0, 0, 0}, SkillNone, 0, 0},
};

}  // namespace

App::~App() {
    shutdown();
}

bool App::init() {
    glfwSetErrorCallback(on_glfw_error);
    if (!glfwInit()) {
        lews::log::error("glfwInit failed");
        return false;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    window_ = glfwCreateWindow(1280, 720, "midgard", nullptr, nullptr);
    if (!window_) {
        lews::log::error("glfwCreateWindow failed");
        return false;
    }
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);
    glfwSetFramebufferSizeCallback(window_, on_framebuffer_resize);
    // Cursor stays visible — this is a point-and-click game.
    glfwSetWindowUserPointer(window_, this);
    glfwSetScrollCallback(window_, [](GLFWwindow* w, double, double yoff) {
        if (auto* a = static_cast<App*>(glfwGetWindowUserPointer(w))) {
            a->add_zoom(static_cast<float>(yoff));
        }
    });
    glfwGetCursorPos(window_, &last_cursor_x_, &last_cursor_y_);

    glfwGetFramebufferSize(window_, &fb_w_, &fb_h_);
    glViewport(0, 0, fb_w_, fb_h_);

    lews::log::info("GL Renderer: %s",
                    reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    lews::log::raw("\nMidgard prototype:\n"
                   "  Right click - move / attack monster\n"
                   "  Left drag  - rotate camera\n"
                   "  Q / E      - rotate camera (steps)\n"
                   "  Scroll     - zoom\n"
                   "  - / =      - zoom (keyboard)\n"
                   "  Space      - attack (damage monsters)\n"
                   "  1 Heal  2 Bolt  3 Nova - cast skill (uses mana)\n"
                   "  Tab        - toggle level editor\n"
                   "  F3         - toggle debug log\n"
                   "  Esc        - quit\n"
                   "\nEditor: WASD pan, 1-6 tools (raise/lower/wall/spawn/monster/portal),\n"
                   "left-click apply, Ctrl+S save.\n\n");

    const std::string dir = std::string(LEWS_ASSET_DIR) + "/shaders/";
    mesh_sh_ = assets_.load_shader(dir + "midgard_mesh.vert", dir + "midgard_mesh.frag");
    if (!mesh_sh_.valid()) {
        lews::log::error("midgard: shader load failed");
        return false;
    }

    {
        std::vector<lews::Vertex> v;
        std::vector<GLuint> idx;
        build_unit_box(v, idx);
        box_mesh_.upload(v, idx);
        build_quad(v, idx);
        quad_mesh_.upload(v, idx);
    }

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);  // milestone: draw both sides, skip winding worries

    hud_init(hud_);  // 2D screen-space UI pipeline

    // Player entity (components only; position/level set by enter_level).
    player_ = reg_.create();
    reg_.add<Transform>(player_);
    reg_.add<MoveTarget>(player_);
    reg_.add<BoxRender>(player_, BoxRender{{0.7f, 1.8f, 0.7f}, {1.0f, 1.0f, 1.0f}});
    reg_.add<Health>(player_, Health{100.0f, 100.0f});
    reg_.add<Mana>(player_, Mana{50.0f, 50.0f});
    reg_.add<Path>(player_);

    enter_level("start", -1, -1);  // load the first map (ground, spawn, monsters)
    return true;
}

void App::enter_level(const std::string& name, int dest_x, int dest_z) {
    Level lvl;
    if (!load_level(level_path(name), lvl)) {
        lews::log::error("failed to load map: %s", name.c_str());
        return;
    }

    level_name_ = name;
    map_ = lvl.map;
    portals_ = lvl.portals;
    spawn_ = lvl.spawn;
    monster_spawns_ = lvl.monsters;

    rebuild_ground();

    // Place the player at the destination (or the map's own spawn).
    const int sx = dest_x >= 0 ? dest_x : lvl.spawn.x;
    const int sz = dest_z >= 0 ? dest_z : lvl.spawn.y;
    Transform& pt = reg_.get<Transform>(player_);
    pt.pos = glm::vec3(map_.tile_center_x(sx), 0.0f, map_.tile_center_z(sz));
    reg_.get<Path>(player_).active = false;
    reg_.get<MoveTarget>(player_).active = false;
    attack_target_ = lews::Entity{};
    selected_ = lews::Entity{};
    effects_.clear();

    respawn_monsters();

    cam_.target = pt.pos;
    warp_cd_ = 0.6f;  // don't immediately re-trigger a portal on arrival
    lews::log::info("entered map: %s", name.c_str());
}

void App::rebuild_ground() {
    std::vector<lews::Vertex> v;
    std::vector<GLuint> idx;
    build_tilemap_mesh(map_, v, idx);
    ground_mesh_.upload(v, idx);
}

void App::respawn_monsters() {
    for (lews::Entity m : monsters_)
        if (reg_.alive(m)) reg_.destroy(m);
    monsters_.clear();
    for (const glm::ivec2& ms : monster_spawns_) {
        lews::Entity m = reg_.create();
        Transform mt;
        mt.pos = glm::vec3(map_.tile_center_x(ms.x), 0.0f, map_.tile_center_z(ms.y));
        reg_.add<Transform>(m, mt);
        reg_.add<BoxRender>(m, BoxRender{{0.9f, 0.9f, 0.9f}, {1.0f, 0.70f, 0.78f}});
        reg_.add<Health>(m, Health{50.0f, 50.0f});
        reg_.add<MoveTarget>(m, MoveTarget{glm::vec3(0.0f), false, 3.0f});
        reg_.add<Aggro>(m);
        monsters_.push_back(m);
    }
}

void App::apply_tool(int tx, int tz) {
    if (!map_.in_bounds(tx, tz)) return;
    const int id = map_.idx(tx, tz);
    switch (edit_tool_) {
        case 0: map_.level[id] = std::min(9, map_.level[id] + 1); rebuild_ground(); break;
        case 1: map_.level[id] = std::max(0, map_.level[id] - 1); rebuild_ground(); break;
        case 2: map_.blocked[id] = map_.blocked[id] ? 0 : 1; break;
        case 3: spawn_ = glm::ivec2(tx, tz); lews::log::info("spawn set (%d,%d)", tx, tz); break;
        case 4: {
            auto it = std::find_if(monster_spawns_.begin(), monster_spawns_.end(),
                                   [&](const glm::ivec2& p) { return p.x == tx && p.y == tz; });
            if (it != monster_spawns_.end()) monster_spawns_.erase(it);
            else monster_spawns_.push_back(glm::ivec2(tx, tz));
            respawn_monsters();
            break;
        }
        case 5: {
            auto it = std::find_if(portals_.begin(), portals_.end(),
                                   [&](const Portal& p) { return p.tx == tx && p.tz == tz; });
            if (it != portals_.end()) {
                portals_.erase(it);
            } else {
                Portal p;
                p.tx = tx; p.tz = tz;
                p.target = (level_name_ == "start") ? "cave" : "start";
                p.dest_x = 2; p.dest_z = 2;
                portals_.push_back(p);
                lews::log::info("portal added -> %s (edit target/dest in the .map)", p.target.c_str());
            }
            break;
        }
    }
}

void App::editor_update(float dt, double mx, double my, bool left_click) {
    // Pan the camera target with WASD.
    const glm::vec3 eye = cam_.eye();
    glm::vec3 f(cam_.target.x - eye.x, 0.0f, cam_.target.z - eye.z);
    if (glm::length(f) > 1e-4f) f = glm::normalize(f);
    const glm::vec3 r = glm::normalize(glm::cross(f, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float pan = cam_.distance * dt * 1.2f;
    if (glfwGetKey(window_, GLFW_KEY_W) == GLFW_PRESS) cam_.target += f * pan;
    if (glfwGetKey(window_, GLFW_KEY_S) == GLFW_PRESS) cam_.target -= f * pan;
    if (glfwGetKey(window_, GLFW_KEY_D) == GLFW_PRESS) cam_.target += r * pan;
    if (glfwGetKey(window_, GLFW_KEY_A) == GLFW_PRESS) cam_.target -= r * pan;

    // Tool select with 1-6.
    for (int i = 0; i < 6; ++i)
        if (glfwGetKey(window_, GLFW_KEY_1 + i) == GLFW_PRESS) edit_tool_ = i;

    // Hovered tile (cursor -> ground plane).
    int ww = fb_w_, wh = fb_h_;
    glfwGetWindowSize(window_, &ww, &wh);
    const float aspect = wh > 0 ? static_cast<float>(ww) / wh : 1.0f;
    const glm::mat4 vp = cam_.proj(aspect) * cam_.view();
    glm::vec3 ro, rd;
    screen_ray(mx, my, ww, wh, vp, ro, rd);
    glm::vec3 hit;
    hovered_tile_ = glm::ivec2(-1, -1);
    if (ray_plane_y(ro, rd, 0.0f, hit)) {
        int tx, tz;
        map_.world_to_tile(hit.x, hit.z, tx, tz);
        if (map_.in_bounds(tx, tz)) hovered_tile_ = glm::ivec2(tx, tz);
    }

    if (left_click && hovered_tile_.x >= 0) apply_tool(hovered_tile_.x, hovered_tile_.y);

    // Ctrl+S saves the map.
    const bool ctrl = glfwGetKey(window_, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
                      glfwGetKey(window_, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;
    const bool s = glfwGetKey(window_, GLFW_KEY_S) == GLFW_PRESS;
    if (ctrl && s && !key_s_prev_) save_level();
    key_s_prev_ = s;
}

void App::save_level() {
    const std::string path = level_path(level_name_);
    std::ofstream f(path);
    if (!f) {
        lews::log::error("save failed: %s", path.c_str());
        return;
    }
    f << "name " << level_name_ << "\n";
    f << "size " << map_.w << " " << map_.h << "\n";
    f << "tile " << map_.tile << "\n";
    f << "step " << map_.step << "\n";
    f << "spawn " << spawn_.x << " " << spawn_.y << "\n";
    f << "tiles\n";
    for (int z = 0; z < map_.h; ++z) {
        for (int x = 0; x < map_.w; ++x)
            f << static_cast<char>('0' + std::min(9, std::max(0, map_.level[map_.idx(x, z)])));
        f << "\n";
    }
    f << "blocked\n";
    for (int z = 0; z < map_.h; ++z) {
        for (int x = 0; x < map_.w; ++x) f << (map_.blocked[map_.idx(x, z)] ? '#' : '.');
        f << "\n";
    }
    for (const Portal& p : portals_)
        f << "portal " << p.tx << " " << p.tz << " " << p.target << " " << p.dest_x << " " << p.dest_z << "\n";
    for (const glm::ivec2& m : monster_spawns_)
        f << "monster " << m.x << " " << m.y << "\n";
    lews::log::info("saved map: %s", path.c_str());
}

void App::run() {
    lews::FrameClock clock;
    while (!glfwWindowShouldClose(window_)) {
        const float dt = clock.tick();
        update(dt);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
    }
}

void App::add_zoom(float scroll_dy) {
    // Step scales with current distance so zooming feels even far in / far out,
    // and is large enough to be obvious on a trackpad's small scroll deltas.
    cam_.distance = glm::clamp(cam_.distance - scroll_dy * cam_.distance * 0.15f,
                               6.0f, 70.0f);
}

void App::set_path_to(int gx, int gz, const glm::vec3& final_point) {
    Transform& t = reg_.get<Transform>(player_);
    int sx, sz;
    map_.world_to_tile(t.pos.x, t.pos.z, sx, sz);
    const std::vector<glm::ivec2> tiles = find_path(map_, sx, sz, gx, gz);

    Path& path = reg_.get<Path>(player_);
    reg_.get<MoveTarget>(player_).active = false;
    path.pts.clear();
    path.i = 0;
    path.active = false;
    if (tiles.empty()) return;  // unreachable

    std::vector<glm::vec3> raw;
    for (std::size_t k = 1; k < tiles.size(); ++k) {
        raw.push_back(glm::vec3(map_.tile_center_x(tiles[k].x), 0.0f,
                                map_.tile_center_z(tiles[k].y)));
    }
    raw.push_back(final_point);  // land on the exact clicked point
    path.pts = smooth_path(map_, t.pos, raw);
    path.active = !path.pts.empty();
    if (path.active) {
        const glm::vec3 d = path.pts[0] - t.pos;
        if (std::hypot(d.x, d.z) > 1e-4f) t.yaw = std::atan2(d.x, d.z);
    }
}

lews::Entity App::pick_monster(double mx, double my) {
    int ww = fb_w_, wh = fb_h_;
    glfwGetWindowSize(window_, &ww, &wh);
    const float aspect = wh > 0 ? static_cast<float>(ww) / wh : 1.0f;
    const glm::mat4 vp = cam_.proj(aspect) * cam_.view();
    glm::vec3 ro, rd;
    screen_ray(mx, my, ww, wh, vp, ro, rd);

    lews::Entity picked;
    float best = 1e30f;
    for (lews::Entity m : monsters_) {
        const Transform& t = reg_.get<Transform>(m);
        const BoxRender& b = reg_.get<BoxRender>(m);
        const glm::vec3 mn(t.pos.x - b.size.x * 0.5f, t.pos.y, t.pos.z - b.size.z * 0.5f);
        const glm::vec3 mx3(t.pos.x + b.size.x * 0.5f, t.pos.y + b.size.y, t.pos.z + b.size.z * 0.5f);
        float th = 0.0f;
        if (ray_aabb(ro, rd, mn, mx3, th) && th < best) { best = th; picked = m; }
    }
    return picked;
}

void App::cast_skill(int slot) {
    if (slot < 0 || slot >= 8) return;
    const Skill& s = kSkills[slot];
    if (s.type == SkillNone || skill_cd_[slot] > 0.0f) return;

    Mana& mp = reg_.get<Mana>(player_);
    if (mp.mp < s.cost) {
        lews::log::info("not enough mana for %s", s.name);
        return;
    }

    const glm::vec3 ppos = reg_.get<Transform>(player_).pos;
    bool cast = false;
    if (s.type == SkillHeal) {
        Health& h = reg_.get<Health>(player_);
        h.hp = std::min(h.max_hp, h.hp + s.power);
        effects_.push_back(Effect{2, ppos, ppos, glm::vec3(0.30f, 0.95f, 0.45f), 0.0f, 0.5f, 0.0f});
        cast = true;
    } else if (s.type == SkillBolt) {
        // Prefer the selected enemy, then the attack target, then nearest.
        lews::Entity tgt = (selected_.valid() && reg_.alive(selected_)) ? selected_
                                                                        : attack_target_;
        if (!(tgt.valid() && reg_.alive(tgt))) {
            float best = 12.0f;
            lews::Entity bestE;
            for (lews::Entity m : monsters_) {
                if (!reg_.alive(m)) continue;
                const glm::vec3 mp2 = reg_.get<Transform>(m).pos;
                const float d = std::hypot(mp2.x - ppos.x, mp2.z - ppos.z);
                if (d < best) { best = d; bestE = m; }
            }
            tgt = bestE;
        }
        if (tgt.valid() && reg_.alive(tgt)) {
            const glm::vec3 tp = reg_.get<Transform>(tgt).pos;
            reg_.get<Health>(tgt).hp -= s.power;
            effects_.push_back(Effect{1, ppos, tp, glm::vec3(0.95f, 0.60f, 0.20f), 0.0f, 0.18f, 0.0f});
            cast = true;
        } else {
            lews::log::info("Bolt: no target in range");
        }
    } else if (s.type == SkillNova) {
        for (lews::Entity m : monsters_) {
            if (!reg_.alive(m)) continue;
            const glm::vec3 mp2 = reg_.get<Transform>(m).pos;
            if (std::hypot(mp2.x - ppos.x, mp2.z - ppos.z) <= s.radius)
                reg_.get<Health>(m).hp -= s.power;
        }
        effects_.push_back(Effect{0, ppos, ppos, glm::vec3(0.60f, 0.45f, 0.97f), 0.0f, 0.5f, s.radius});
        cast = true;
    }

    if (cast) {
        mp.mp -= s.cost;
        skill_cd_[slot] = s.cd;
        hotbar_sel_ = slot;
        lews::log::info("cast %s", s.name);
    }
}

void App::update(float dt) {
    if (glfwGetKey(window_, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    }

    assets_.reload_changed();  // hot-reload shaders

    // Mode toggles: Tab = level editor, F3 = debug.
    {
        const bool tab = glfwGetKey(window_, GLFW_KEY_TAB) == GLFW_PRESS;
        if (tab && !key_tab_prev_) {
            edit_mode_ = !edit_mode_;
            effects_.clear();
            lews::log::info("edit mode: %s", edit_mode_ ? "ON" : "OFF");
        }
        key_tab_prev_ = tab;
        const bool f3 = glfwGetKey(window_, GLFW_KEY_F3) == GLFW_PRESS;
        if (f3 && !key_f3_prev_) {
            debug_ = !debug_;
            lews::log::info("debug: %s", debug_ ? "ON" : "OFF");
        }
        key_f3_prev_ = f3;
    }

    // Q/E rotate the camera in 45-degree steps (both modes).
    const bool q = glfwGetKey(window_, GLFW_KEY_Q) == GLFW_PRESS;
    const bool e = glfwGetKey(window_, GLFW_KEY_E) == GLFW_PRESS;
    if (q && !key_q_prev_) cam_.yaw -= glm::radians(45.0f);
    if (e && !key_e_prev_) cam_.yaw += glm::radians(45.0f);
    key_q_prev_ = q;
    key_e_prev_ = e;

    // Keyboard zoom (both modes).
    const float zstep = cam_.distance * dt * 1.5f;
    if (glfwGetKey(window_, GLFW_KEY_MINUS) == GLFW_PRESS)
        cam_.distance = glm::clamp(cam_.distance + zstep, 6.0f, 70.0f);
    if (glfwGetKey(window_, GLFW_KEY_EQUAL) == GLFW_PRESS)
        cam_.distance = glm::clamp(cam_.distance - zstep, 6.0f, 70.0f);

    // Cursor + left-drag camera orbit (both modes). left_click = released
    // without dragging (used for selection / editor tool).
    double mx, my;
    glfwGetCursorPos(window_, &mx, &my);
    const bool ml = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (ml && !mouse_left_prev_) {
        press_x_ = mx;
        press_y_ = my;
        dragging_ = false;
    }
    if (ml) {
        const double dx = mx - last_cursor_x_;
        const double dy = my - last_cursor_y_;
        if (std::hypot(mx - press_x_, my - press_y_) > 5.0) dragging_ = true;
        if (dragging_) {
            const float sens = 0.006f;
            cam_.yaw -= static_cast<float>(dx) * sens;
            cam_.pitch += static_cast<float>(dy) * sens;
            cam_.pitch = glm::clamp(cam_.pitch, glm::radians(15.0f), glm::radians(85.0f));
        }
    }
    const bool left_click = (!ml && mouse_left_prev_ && !dragging_);
    mouse_left_prev_ = ml;
    last_cursor_x_ = mx;
    last_cursor_y_ = my;

    // Debug: log stats to the console once a second.
    if (debug_) {
        dbg_timer_ += dt;
        if (dbg_timer_ >= 1.0) {
            const glm::vec3 pp = reg_.get<Transform>(player_).pos;
            int px, pz;
            map_.world_to_tile(pp.x, pp.z, px, pz);
            const Health& h = reg_.get<Health>(player_);
            const Mana& m2 = reg_.get<Mana>(player_);
            lews::log::info("[dbg] fps~%.0f map=%s tile=(%d,%d) hp=%.0f/%.0f mp=%.0f/%.0f mobs=%zu",
                            dt > 0.0f ? 1.0f / dt : 0.0f, level_name_.c_str(), px, pz,
                            h.hp, h.max_hp, m2.mp, m2.max_mp, monsters_.size());
            dbg_timer_ = 0.0;
        }
    }

    // Editor mode replaces gameplay with level editing.
    if (edit_mode_) {
        editor_update(dt, mx, my, left_click);
        return;
    }

    // ---- gameplay ----

    // A quick left click selects the monster under the cursor.
    if (left_click) selected_ = pick_monster(mx, my);

    // Skill cooldowns tick; number keys 1-8 cast.
    for (int i = 0; i < 8; ++i) {
        if (skill_cd_[i] > 0.0f) skill_cd_[i] = std::max(0.0f, skill_cd_[i] - dt);
        const bool k = glfwGetKey(window_, GLFW_KEY_1 + i) == GLFW_PRESS;
        if (k && !skill_prev_[i]) cast_skill(i);
        skill_prev_[i] = k;
    }

    // Right CLICK: attack the monster under the cursor, else move there.
    const bool mr = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    if (mr && !mouse_right_prev_) {
        int ww = fb_w_, wh = fb_h_;
        glfwGetWindowSize(window_, &ww, &wh);
        const float aspect = wh > 0 ? static_cast<float>(ww) / wh : 1.0f;
        const glm::mat4 vp = cam_.proj(aspect) * cam_.view();
        glm::vec3 ro, rd;
        screen_ray(mx, my, ww, wh, vp, ro, rd);

        lews::Entity picked = pick_monster(mx, my);
        if (picked.valid()) {
            attack_target_ = picked;
            attack_cd_ = 0.0f;
            const glm::vec3 tp = reg_.get<Transform>(picked).pos;
            int gx, gz;
            map_.world_to_tile(tp.x, tp.z, gx, gz);
            set_path_to(gx, gz, glm::vec3(tp.x, 0.0f, tp.z));
        } else {
            attack_target_ = lews::Entity{};
            glm::vec3 hit;
            if (ray_plane_y(ro, rd, 0.0f, hit)) {
                int gx, gz;
                map_.world_to_tile(hit.x, hit.z, gx, gz);
                if (map_.in_bounds(gx, gz) && !map_.blocked_at(gx, gz)) {
                    set_path_to(gx, gz, glm::vec3(hit.x, 0.0f, hit.z));
                }
            }
        }
    }
    mouse_right_prev_ = mr;

    // Combat: chase path was set on click; once in range, stop and hit.
    if (attack_target_.valid() && reg_.alive(attack_target_)) {
        Transform& pt = reg_.get<Transform>(player_);
        const glm::vec3 tpos = reg_.get<Transform>(attack_target_).pos;
        const glm::vec3 to = glm::vec3(tpos.x - pt.pos.x, 0.0f, tpos.z - pt.pos.z);
        const float dist = std::sqrt(to.x * to.x + to.z * to.z);
        if (dist > 1e-4f) pt.yaw = std::atan2(to.x, to.z);
        if (dist <= kAttackRange) {
            reg_.get<Path>(player_).active = false;
            reg_.get<MoveTarget>(player_).active = false;
            attack_cd_ -= dt;
            if (attack_cd_ <= 0.0f) {
                reg_.get<Health>(attack_target_).hp -= kAttackDamage;
                attack_cd_ = kAttackCooldown;
            }
        } else {
            Path& path = reg_.get<Path>(player_);
            if (!path.active) {
                int gx, gz;
                map_.world_to_tile(tpos.x, tpos.z, gx, gz);
                set_path_to(gx, gz, glm::vec3(tpos.x, 0.0f, tpos.z));
            }
        }
    } else {
        attack_target_ = lews::Entity{};
    }

    // Aggro AI: monsters chase + attack the player.
    {
        const glm::vec3 ppos = reg_.get<Transform>(player_).pos;
        Health& php = reg_.get<Health>(player_);
        reg_.view<Transform, MoveTarget, Aggro>(
            [&](lews::Entity, Transform& t, MoveTarget& mt, Aggro& ai) {
                const glm::vec3 to(ppos.x - t.pos.x, 0.0f, ppos.z - t.pos.z);
                const float d = std::sqrt(to.x * to.x + to.z * to.z);
                ai.cooldown -= dt;
                if (d > ai.range) {
                    mt.active = false;
                    return;
                }
                if (d > 1e-4f) t.yaw = std::atan2(to.x, to.z);
                if (d > ai.attack_range) {
                    mt.dest = glm::vec3(ppos.x, 0.0f, ppos.z);
                    mt.active = true;
                } else {
                    mt.active = false;
                    if (ai.cooldown <= 0.0f) {
                        php.hp -= ai.damage;
                        ai.cooldown = ai.attack_cd;
                    }
                }
            });
    }

    // Step toward a point with collision; true when reached/blocked.
    auto step_toward = [&](Transform& t, const glm::vec3& target, float speed) -> bool {
        const glm::vec3 to(target.x - t.pos.x, 0.0f, target.z - t.pos.z);
        const float dist = std::sqrt(to.x * to.x + to.z * to.z);
        if (dist < 0.08f) return true;
        const glm::vec3 dir = to / dist;
        const glm::vec3 cand = t.pos + dir * std::min(speed * dt, dist);
        int cx, cz, nx, nz;
        map_.world_to_tile(t.pos.x, t.pos.z, cx, cz);
        map_.world_to_tile(cand.x, cand.z, nx, nz);
        if (!tile_walkable_from(map_, map_.level_at(cx, cz), nx, nz)) return true;
        t.pos.x = cand.x;
        t.pos.z = cand.z;
        const float target_yaw = std::atan2(dir.x, dir.z);
        float d = target_yaw - t.yaw;
        while (d > 3.14159265f) d -= 6.2831853f;
        while (d < -3.14159265f) d += 6.2831853f;
        t.yaw += d * std::min(1.0f, dt * 12.0f);
        return false;
    };

    // Move system: follow a Path if active, else a straight MoveTarget.
    reg_.view<Transform, MoveTarget>([&](lews::Entity ent, Transform& t, MoveTarget& mt) {
        if (Path* p = reg_.try_get<Path>(ent); p && p->active) {
            if (p->i >= p->pts.size()) {
                p->active = false;
            } else if (step_toward(t, p->pts[p->i], mt.speed)) {
                ++p->i;
                if (p->i >= p->pts.size()) p->active = false;
            }
            return;
        }
        if (mt.active && step_toward(t, mt.dest, mt.speed)) mt.active = false;
    });

    // Height: every entity rests on top of its tile.
    reg_.view<Transform>([&](lews::Entity, Transform& t) {
        const float gy = map_.ground_y(t.pos.x, t.pos.z);
        t.pos.y += (gy - t.pos.y) * std::min(1.0f, dt * 10.0f);
    });

    // Regen.
    reg_.view<Health>([dt](lews::Entity, Health& hc) {
        hc.hp = std::min(hc.max_hp, hc.hp + 4.0f * dt);
    });
    {
        Mana& mp = reg_.get<Mana>(player_);
        mp.mp = std::min(mp.max_mp, mp.mp + 8.0f * dt);
    }

    // Space = test attack on all monsters; cleanup the dead.
    const bool space = glfwGetKey(window_, GLFW_KEY_SPACE) == GLFW_PRESS;
    if (space && !key_space_prev_) {
        for (lews::Entity m : monsters_) {
            if (Health* hc = reg_.try_get<Health>(m)) hc->hp -= 15.0f;
        }
    }
    key_space_prev_ = space;
    for (auto it = monsters_.begin(); it != monsters_.end();) {
        const Health* hc = reg_.try_get<Health>(*it);
        if (hc && hc->hp <= 0.0f) {
            reg_.destroy(*it);
            it = monsters_.erase(it);
        } else {
            ++it;
        }
    }

    // Age & expire skill effects.
    for (Effect& ef : effects_) ef.age += dt;
    effects_.erase(std::remove_if(effects_.begin(), effects_.end(),
                                  [](const Effect& ef) { return ef.age >= ef.dur; }),
                   effects_.end());

    // Player death -> respawn at this map's spawn.
    {
        Health& php = reg_.get<Health>(player_);
        if (php.hp <= 0.0f) {
            php.hp = php.max_hp;
            Mana& pmp = reg_.get<Mana>(player_);
            pmp.mp = pmp.max_mp;
            reg_.get<Transform>(player_).pos =
                glm::vec3(map_.tile_center_x(spawn_.x), 0.0f, map_.tile_center_z(spawn_.y));
            reg_.get<Path>(player_).active = false;
            reg_.get<MoveTarget>(player_).active = false;
            attack_target_ = lews::Entity{};
            lews::log::info("player died -- respawned");
        }
    }

    // Warp portals.
    if (warp_cd_ > 0.0f) {
        warp_cd_ -= dt;
    } else {
        const glm::vec3 pp = reg_.get<Transform>(player_).pos;
        int px, pz;
        map_.world_to_tile(pp.x, pp.z, px, pz);
        for (const Portal& portal : portals_) {
            if (portal.tx == px && portal.tz == pz) {
                enter_level(portal.target, portal.dest_x, portal.dest_z);
                break;
            }
        }
    }

    // Camera follows the player.
    const glm::vec3 ppos = reg_.get<Transform>(player_).pos;
    cam_.target += (ppos - cam_.target) * std::min(1.0f, dt * 8.0f);
}

void App::render() {
    glfwGetFramebufferSize(window_, &fb_w_, &fb_h_);
    const float aspect = fb_h_ > 0 ? static_cast<float>(fb_w_) / fb_h_ : 1.0f;
    const glm::mat4 vp = cam_.proj(aspect) * cam_.view();

    glClearColor(0.45f, 0.62f, 0.78f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    lews::Shader& sh = assets_.shader(mesh_sh_);
    sh.use();
    sh.set_vec3("u_light_dir", kLightDir);
    sh.set_float("u_alpha", 1.0f);  // opaque by default; effects lower it

    // Ground (model = identity, single color).
    sh.set_int("u_use_face_palette", 0);
    sh.set_mat4("u_model", glm::mat4(1.0f));
    sh.set_mat4("u_mvp", vp);
    sh.set_vec3("u_color", glm::vec3(0.35f, 0.6f, 0.32f));
    ground_mesh_.draw();

    // Obstacles: a grey block on every blocked tile (these stop movement).
    for (int tz = 0; tz < map_.h; ++tz) {
        for (int tx = 0; tx < map_.w; ++tx) {
            if (!map_.blocked[map_.idx(tx, tz)]) continue;
            glm::mat4 model(1.0f);
            model = glm::translate(model, glm::vec3(
                map_.tile_center_x(tx),
                map_.y_at_level(map_.level[map_.idx(tx, tz)]),
                map_.tile_center_z(tz)));
            model = glm::scale(model, glm::vec3(map_.tile * 0.98f, 1.3f, map_.tile * 0.98f));
            sh.set_mat4("u_model", model);
            sh.set_mat4("u_mvp", vp * model);
            sh.set_vec3("u_color", glm::vec3(0.5f, 0.5f, 0.55f));
            box_mesh_.draw();
        }
    }

    // Warp portals: bright magenta pillars you can step onto.
    for (const Portal& portal : portals_) {
        const float y = map_.y_at_level(map_.level[map_.idx(portal.tx, portal.tz)]);
        glm::mat4 model(1.0f);
        model = glm::translate(model, glm::vec3(map_.tile_center_x(portal.tx), y,
                                                map_.tile_center_z(portal.tz)));
        model = glm::scale(model, glm::vec3(0.8f, 2.4f, 0.8f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", glm::vec3(0.85f, 0.25f, 0.95f));
        box_mesh_.draw();
    }

    // Editor: highlight the hovered tile (yellow).
    if (edit_mode_ && hovered_tile_.x >= 0 && map_.in_bounds(hovered_tile_.x, hovered_tile_.y)) {
        const int tx = hovered_tile_.x, tz = hovered_tile_.y;
        const float y = map_.y_at_level(map_.level[map_.idx(tx, tz)]);
        glm::mat4 model(1.0f);
        model = glm::translate(model, glm::vec3(map_.tile_center_x(tx), y + 0.06f, map_.tile_center_z(tz)));
        model = glm::scale(model, glm::vec3(map_.tile * 0.98f, 0.05f, map_.tile * 0.98f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", glm::vec3(1.0f, 0.9f, 0.25f));
        box_mesh_.draw();
    }

    // Editor/debug: mark the spawn tile (white).
    if ((edit_mode_ || debug_) && map_.in_bounds(spawn_.x, spawn_.y)) {
        const float y = map_.y_at_level(map_.level[map_.idx(spawn_.x, spawn_.y)]);
        glm::mat4 model(1.0f);
        model = glm::translate(model, glm::vec3(map_.tile_center_x(spawn_.x), y + 0.05f, map_.tile_center_z(spawn_.y)));
        model = glm::scale(model, glm::vec3(0.9f, 0.05f, 0.9f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", glm::vec3(0.95f, 0.95f, 0.95f));
        box_mesh_.draw();
    }

    // Dota-style move marker: a flat green pad where the player is headed.
    const MoveTarget& pmt = reg_.get<MoveTarget>(player_);
    if (pmt.active) {
        glm::mat4 model(1.0f);
        model = glm::translate(model, pmt.dest + glm::vec3(0.0f, 0.02f, 0.0f));
        model = glm::scale(model, glm::vec3(0.6f, 0.06f, 0.6f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", glm::vec3(0.2f, 0.95f, 0.5f));
        box_mesh_.draw();
    }

    // Attack-target marker: a red pad under the monster being attacked.
    if (attack_target_.valid() && reg_.alive(attack_target_)) {
        const Transform& tt = reg_.get<Transform>(attack_target_);
        glm::mat4 model(1.0f);
        model = glm::translate(model, tt.pos + glm::vec3(0.0f, 0.03f, 0.0f));
        model = glm::scale(model, glm::vec3(1.1f, 0.06f, 1.1f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", glm::vec3(0.95f, 0.2f, 0.2f));
        box_mesh_.draw();
    }

    // Selection ring (cyan) under the left-click-selected monster.
    if (selected_.valid() && reg_.alive(selected_)) {
        const Transform& st = reg_.get<Transform>(selected_);
        glm::mat4 model(1.0f);
        model = glm::translate(model, st.pos + glm::vec3(0.0f, 0.04f, 0.0f));
        model = glm::scale(model, glm::vec3(1.25f, 0.05f, 1.25f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", glm::vec3(0.2f, 0.9f, 0.95f));
        box_mesh_.draw();
    }

    // Entities: one shared unit box, faces colored by id so orientation reads.
    sh.set_int("u_use_face_palette", 1);
    reg_.view<Transform, BoxRender>([&](lews::Entity, Transform& t, BoxRender& b) {
        glm::mat4 model(1.0f);
        model = glm::translate(model, t.pos);
        model = glm::rotate(model, t.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::scale(model, b.size);
        sh.set_mat4("u_model", model);
        sh.set_mat4("u_mvp", vp * model);
        sh.set_vec3("u_color", b.color);
        box_mesh_.draw();
    });

    // Facing "nose": a dark nub poking out the player's front (+Z), on top, so
    // the heading is unmistakable even from a steep top-down angle.
    {
        const Transform& t = reg_.get<Transform>(player_);
        const BoxRender& b = reg_.get<BoxRender>(player_);
        glm::mat4 m(1.0f);
        m = glm::translate(m, t.pos);
        m = glm::rotate(m, t.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        m = glm::translate(m, glm::vec3(0.0f, b.size.y * 0.85f, b.size.z * 0.5f));
        m = glm::scale(m, glm::vec3(0.22f, 0.22f, 0.45f));
        sh.set_int("u_use_face_palette", 0);
        sh.set_mat4("u_model", m);
        sh.set_mat4("u_mvp", vp * m);
        sh.set_vec3("u_color", glm::vec3(0.05f, 0.05f, 0.06f));
        box_mesh_.draw();
    }

    // Skill effects: translucent, fade out over their lifetime.
    if (!effects_.empty()) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        sh.set_int("u_use_face_palette", 0);
        for (const Effect& e : effects_) {
            const float t = e.dur > 0.0f ? glm::clamp(e.age / e.dur, 0.0f, 1.0f) : 1.0f;
            const float alpha = 1.0f - t;
            glm::mat4 m(1.0f);
            if (e.type == 0) {  // Nova: a flat disc that grows outward
                const float r = e.radius * t;
                m = glm::translate(m, e.a + glm::vec3(0.0f, 0.05f, 0.0f));
                m = glm::scale(m, glm::vec3(r * 2.0f, 0.05f, r * 2.0f));
                sh.set_float("u_alpha", alpha * 0.5f);
            } else if (e.type == 1) {  // Bolt: a thin beam from caster to target
                const glm::vec3 mid = (e.a + e.b) * 0.5f + glm::vec3(0.0f, 0.9f, 0.0f);
                const glm::vec3 d = e.b - e.a;
                const float len = std::sqrt(d.x * d.x + d.z * d.z);
                m = glm::translate(m, mid);
                m = glm::rotate(m, std::atan2(d.x, d.z), glm::vec3(0.0f, 1.0f, 0.0f));
                m = glm::scale(m, glm::vec3(0.12f, 0.12f, std::max(len, 0.1f)));
                sh.set_float("u_alpha", alpha);
            } else {  // Heal: a glow column on the caster
                m = glm::translate(m, e.a);
                m = glm::scale(m, glm::vec3(1.2f, 2.2f, 1.2f));
                sh.set_float("u_alpha", alpha * 0.5f);
            }
            sh.set_mat4("u_model", m);
            sh.set_mat4("u_mvp", vp * m);
            sh.set_vec3("u_color", e.color);
            box_mesh_.draw();
        }
        sh.set_float("u_alpha", 1.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // Floating health bars: camera-facing quads above each entity, drawn on
    // top of everything (depth test off).
    glDisable(GL_DEPTH_TEST);
    const glm::vec3 cfwd = glm::normalize(cam_.target - cam_.eye());
    const glm::vec3 cright = glm::normalize(glm::cross(cfwd, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 cup = glm::normalize(glm::cross(cright, cfwd));
    sh.set_int("u_use_face_palette", 0);
    auto draw_bar = [&](const glm::vec3& left, float width, float height, const glm::vec3& color) {
        glm::mat4 m(1.0f);
        m[0] = glm::vec4(cright * width, 0.0f);
        m[1] = glm::vec4(cup * height, 0.0f);
        m[2] = glm::vec4(-cfwd, 0.0f);
        m[3] = glm::vec4(left, 1.0f);
        sh.set_mat4("u_model", m);
        sh.set_mat4("u_mvp", vp * m);
        sh.set_vec3("u_color", color);
        quad_mesh_.draw();
    };
    reg_.view<Transform, BoxRender, Health>([&](lews::Entity, Transform& t, BoxRender& b, Health& hc) {
        const float W = 1.1f, H = 0.14f;
        const glm::vec3 head = t.pos + glm::vec3(0.0f, b.size.y + 0.5f, 0.0f);
        const glm::vec3 left = head - cright * (W * 0.5f);
        draw_bar(left, W, H, glm::vec3(0.08f, 0.08f, 0.10f));  // background
        const float f = glm::clamp(hc.hp / hc.max_hp, 0.0f, 1.0f);
        if (f > 0.001f) draw_bar(left - cfwd * 0.02f, W * f, H, hp_color(f));  // fill
    });
    glEnable(GL_DEPTH_TEST);

    // -------- 2D screen-space HUD: health + mana bars and skill hotbar --------
    hud_begin(hud_, fb_w_, fb_h_, 0);  // no atlas; solid fills only

    // Health (green) over mana (blue), bottom-left. Sized relative to the
    // framebuffer so it looks the same on Retina / any resolution.
    {
        const Health& php = reg_.get<Health>(player_);
        const Mana& pmp = reg_.get<Mana>(player_);
        const float bw = fb_w_ * 0.22f;
        const float bh = fb_h_ * 0.028f;
        const float bx = fb_h_ * 0.03f;
        const float g = fb_h_ * 0.008f;
        const float hpy = fb_h_ - fb_h_ * 0.03f - bh * 2.0f - g;
        const float mpy = hpy + bh + g;

        const float hf = glm::clamp(php.hp / php.max_hp, 0.0f, 1.0f);
        hud_fill(hud_, bx - 3, hpy - 3, bw + 6, bh + 6, glm::vec4(0, 0, 0, 0.55f));
        hud_fill(hud_, bx, hpy, bw, bh, glm::vec4(0.12f, 0.12f, 0.14f, 0.85f));
        hud_fill(hud_, bx, hpy, bw * hf, bh, glm::vec4(hp_color(hf), 1.0f));

        const float mf = glm::clamp(pmp.mp / pmp.max_mp, 0.0f, 1.0f);
        hud_fill(hud_, bx - 3, mpy - 3, bw + 6, bh + 6, glm::vec4(0, 0, 0, 0.55f));
        hud_fill(hud_, bx, mpy, bw, bh, glm::vec4(0.12f, 0.12f, 0.14f, 0.85f));
        hud_fill(hud_, bx, mpy, bw * mf, bh, glm::vec4(0.25f, 0.45f, 0.95f, 1.0f));
    }

    // Skill hotbar, bottom-center: skill color, selected highlight, and a
    // cooldown sweep that shrinks as the skill comes back up.
    {
        const int n = 8;
        const float slot = fb_h_ * 0.075f;
        const float gap = slot * 0.14f;
        const float total = n * slot + (n - 1) * gap;
        const float sx = (fb_w_ - total) * 0.5f;
        const float sy = fb_h_ - slot - fb_h_ * 0.025f;
        for (int i = 0; i < n; ++i) {
            const float x = sx + i * (slot + gap);
            const Skill& s = kSkills[i];
            const bool sel = (i == hotbar_sel_);
            hud_fill(hud_, x - 3, sy - 3, slot + 6, slot + 6,
                     sel ? glm::vec4(1.0f, 0.9f, 0.4f, 0.95f) : glm::vec4(0, 0, 0, 0.5f));
            hud_fill(hud_, x, sy, slot, slot, glm::vec4(0.10f, 0.10f, 0.13f, 0.88f));
            if (s.type != SkillNone) {
                const float pad = slot * 0.16f;
                hud_fill(hud_, x + pad, sy + pad, slot - 2 * pad, slot - 2 * pad,
                         glm::vec4(s.color, 1.0f));
                if (skill_cd_[i] > 0.0f && s.cd > 0.0f) {
                    const float f = skill_cd_[i] / s.cd;  // remaining fraction
                    hud_fill(hud_, x, sy, slot, slot * f, glm::vec4(0, 0, 0, 0.6f));
                }
            }
        }
    }

    // Editor toolbar: red top strip + 6 tool swatches (active highlighted).
    if (edit_mode_) {
        hud_fill(hud_, 0.0f, 0.0f, static_cast<float>(fb_w_), fb_h_ * 0.012f,
                 glm::vec4(0.8f, 0.2f, 0.2f, 0.85f));
        static const glm::vec3 tcol[6] = {
            {0.3f, 0.9f, 0.4f},   {0.3f, 0.5f, 0.95f},  {0.6f, 0.6f, 0.65f},
            {0.95f, 0.95f, 0.95f}, {1.0f, 0.55f, 0.7f}, {0.85f, 0.3f, 0.95f}};
        const float sw = fb_h_ * 0.05f, gp = sw * 0.2f;
        const float x0 = fb_h_ * 0.02f, y0 = fb_h_ * 0.03f;
        for (int i = 0; i < 6; ++i) {
            const float x = x0 + i * (sw + gp);
            const bool a = (i == edit_tool_);
            hud_fill(hud_, x - 3, y0 - 3, sw + 6, sw + 6,
                     a ? glm::vec4(1.0f, 0.9f, 0.3f, 1.0f) : glm::vec4(0, 0, 0, 0.5f));
            hud_fill(hud_, x, y0, sw, sw, glm::vec4(tcol[i], 1.0f));
        }
    }

    hud_end(hud_);
    glDisable(GL_CULL_FACE);  // hud_end re-enabled culling; midgard wants it off
}

void App::shutdown() {
    if (shut_down_) return;
    shut_down_ = true;
    ground_mesh_.destroy();
    box_mesh_.destroy();
    quad_mesh_.destroy();
    hud_shutdown(hud_);
    assets_.shutdown();
    if (window_) glfwDestroyWindow(window_);
    glfwTerminate();
}

}  // namespace mid
