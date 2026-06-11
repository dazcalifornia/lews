#pragma once

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "core/ecs.hpp"
#include "render/assets.hpp"
#include "render/hud.hpp"
#include "render/mesh.hpp"
#include "iso_camera.hpp"
#include "level.hpp"
#include "tilemap.hpp"

#include <string>
#include <vector>

namespace mid {

// A short-lived visual effect spawned by a skill cast.
struct Effect {
    int type = 0;          // 0 = Nova ring, 1 = Bolt beam, 2 = Heal glow
    glm::vec3 a{0.0f};     // origin (caster)
    glm::vec3 b{0.0f};     // target (Bolt)
    glm::vec3 color{1.0f};
    float age = 0.0f;
    float dur = 0.4f;
    float radius = 0.0f;   // Nova radius
};

// ---------------------------------------------------------------------------
// App (Midgard)
// ---------------------------------------------------------------------------
// A Ragnarok-style isometric prototype built on the lews engine: it reuses the
// ECS, the Assets registry (shaders + hot-reload), and the Mesh abstraction,
// but has its own loop with a *visible* cursor for click-to-move.
class App {
public:
    App() = default;
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    bool init();
    void run();

    void add_zoom(float scroll_dy);  // called from the GLFW scroll callback

private:
    void update(float dt);
    void render();
    void shutdown();

    // Pathfind the player to tile (gx,gz), ending at final_point; sets its Path.
    void set_path_to(int gx, int gz, const glm::vec3& final_point);

    // Cast the skill in hotbar slot `slot` (spends mana, starts cooldown).
    void cast_skill(int slot);

    // Return the monster under the cursor (or a null entity).
    lews::Entity pick_monster(double mx, double my);

    // Load a map and place the player; dest < 0 uses the map's own spawn.
    void enter_level(const std::string& name, int dest_x, int dest_z);
    void rebuild_ground();    // re-mesh the current TileMap
    void respawn_monsters();  // (re)create monster entities from spawn list

    // In-game editor.
    void editor_update(float dt, double mx, double my, bool left_click);
    void apply_tool(int tx, int tz);  // apply the current tool to a tile
    void save_level();                // write the current map back to its .map

    GLFWwindow* window_ = nullptr;
    int fb_w_ = 1, fb_h_ = 1;
    bool shut_down_ = false;

    lews::Assets assets_;
    lews::ShaderHandle mesh_sh_;
    lews::Mesh ground_mesh_;
    lews::Mesh box_mesh_;
    lews::Mesh quad_mesh_;  // camera-facing health bars
    lews::Hud hud_;         // 2D screen-space UI
    int hotbar_sel_ = 0;
    float skill_cd_[8] = {};    // per-slot cooldown timers
    bool skill_prev_[8] = {};   // per-slot key edge detection

    IsoCamera cam_;
    TileMap map_;
    std::vector<Portal> portals_;  // warp portals on the current map
    float warp_cd_ = 0.0f;         // brief lockout after a warp
    std::string level_name_;       // current map (for saving)
    glm::ivec2 spawn_{0, 0};       // current map's spawn tile
    std::vector<glm::ivec2> monster_spawns_;  // current map's monster tiles

    // editor / debug
    bool edit_mode_ = false;
    bool debug_ = false;
    int edit_tool_ = 0;            // 0 raise 1 lower 2 wall 3 spawn 4 monster 5 portal
    glm::ivec2 hovered_tile_{-1, -1};
    bool key_tab_prev_ = false, key_f3_prev_ = false, key_s_prev_ = false;
    double dbg_timer_ = 0.0;
    lews::Registry reg_;
    lews::Entity player_;
    std::vector<lews::Entity> monsters_;
    lews::Entity attack_target_;  // monster the player is attacking (or null)
    lews::Entity selected_;       // monster selected via left-click (or null)
    float attack_cd_ = 0.0f;      // seconds until next attack lands
    std::vector<Effect> effects_; // transient skill visuals

    // input state
    bool mouse_left_prev_ = false;
    bool mouse_right_prev_ = false;    // right-click edge -> one move order
    bool dragging_ = false;            // left-drag is rotating the camera
    double last_cursor_x_ = 0.0, last_cursor_y_ = 0.0;
    double press_x_ = 0.0, press_y_ = 0.0;  // where the left press started
    bool key_q_prev_ = false;
    bool key_e_prev_ = false;
    bool key_space_prev_ = false;
};

}  // namespace mid
