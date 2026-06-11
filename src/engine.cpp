#include "engine.hpp"

#include "core/clock.hpp"
#include "core/log.hpp"
#include "render/renderer.hpp"
#include "game/camera.hpp"
#include "game/components.hpp"
#include "game/player.hpp"
#include "game/scripting.hpp"
#include "game/systems.hpp"
#include "world/world.hpp"

#include <glm/glm.hpp>

#include <cstdio>
#include <cstdlib>
#include <string>

#ifdef LEWS_EDITOR
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>
#endif

namespace lews {

namespace {

void on_glfw_error(int code, const char* desc) {
    log::error("GLFW error %d: %s", code, desc);
}

void on_framebuffer_resize(GLFWwindow*, int width, int height) {
    glViewport(0, 0, width, height);
}

// Save file sits next to the assets dir so it's found regardless of cwd.
std::string save_path() {
    return std::string(LEWS_ASSET_DIR) + "/../lews_save.dat";
}

}  // namespace

Engine::Engine() = default;

Engine::~Engine() {
    shutdown();
}

bool Engine::init() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    glfwSetErrorCallback(on_glfw_error);
    if (!glfwInit()) {
        log::error("glfwInit failed");
        return false;
    }

    // LEWS_TODO(metal): OpenGL 4.1 core context. Metal would create an
    // MTLDevice + CAMetalLayer here instead of these GLFW client-API hints.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    window_ = glfwCreateWindow(1280, 720, "lews", nullptr, nullptr);
    if (!window_) {
        log::error("glfwCreateWindow failed");
        return false;
    }

    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);
    glfwSetFramebufferSizeCallback(window_, on_framebuffer_resize);

    glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }

    glfwGetFramebufferSize(window_, &fb_w_, &fb_h_);
    glViewport(0, 0, fb_w_, fb_h_);

    log::info("GL Vendor:   %s", reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
    log::info("GL Renderer: %s", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    log::info("GL Version:  %s", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    log::info("GLSL:        %s", reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION)));
    log::raw("\nControls:\n"
                "  WASD       - move\n"
                "  Space      - fly up / jump\n"
                "  Ctrl       - fly down\n"
                "  Shift      - sprint\n"
                "  Mouse      - look\n"
                "  LMB (hold) - mine block (hardness varies by type)\n"
                "  RMB        - place hotbar block\n"
                "  1..9       - hotbar slot (grass/dirt/stone/sand/log/planks)\n"
                "  F          - toggle fly / walk\n"
                "  R          - respawn\n"
                "  Esc        - quit\n\n");

    // All GPU rendering state lives in the Renderer (needs a current context).
    if (!renderer_.init()) {
        log::error("renderer init failed");
        return false;
    }

#ifdef LEWS_EDITOR
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window_, true);
    ImGui_ImplOpenGL3_Init("#version 410");
    log::info("editor overlay enabled (LEWS_EDITOR)");
#endif

    // Spawn the player entity and attach its gameplay components. In fly mode
    // the camera position is authoritative; in walk mode the camera is locked
    // to the player's eye, the player has gravity, and Space jumps.
    player_entity_ = registry_.create();

    Camera& cam = registry_.add<Camera>(player_entity_);
    cam.pos = glm::vec3(0.0f, CHUNK_H + 20.0f, 0.0f);
    cam.pitch = -0.4f;

    Player& player = registry_.add<Player>(player_entity_);
    player.pos = glm::vec3(0.0f, CHUNK_H + 20.0f, 0.0f);

    Hotbar& hotbar = registry_.add<Hotbar>(player_entity_);
    hotbar.slots[0] = 1;  // grass
    hotbar.slots[1] = 2;  // dirt
    hotbar.slots[2] = 3;  // stone
    hotbar.slots[3] = 4;  // sand
    hotbar.slots[4] = 5;  // log
    hotbar.slots[5] = 6;  // planks
    hotbar.slots[6] = 7;  // leaves
    // slots 7..8 remain 0 (empty)

    registry_.add<MiningState>(player_entity_);
    registry_.add<PlayerControl>(player_entity_);  // fly_mode defaults true

    // Scripting: wire the world API and run the startup script.
    scripting_ = std::make_unique<Scripting>();
    scripting_->set_block = [this](int x, int y, int z, int type) {
        set_world_block(world_, x, y, z, static_cast<std::uint8_t>(type));
    };
    scripting_->get_block = [this](int x, int y, int z) -> int {
        if (y < 0 || y >= CHUNK_H) return 0;
        const int cx = world_to_chunk(x, CHUNK_W);
        const int cz = world_to_chunk(z, CHUNK_D);
        const Chunk* c = world_.at(cx, cz);
        if (!c || c->voxels.empty()) return 0;
        return c->voxels[v_idx(x - cx * CHUNK_W, y, z - cz * CHUNK_D)];
    };
    scripting_->run_file(std::string(LEWS_ASSET_DIR) + "/scripts/init.lua");

    return true;
}

void Engine::run() {
    FrameClock clock;
    while (!glfwWindowShouldClose(window_)) {
        const float dt = clock.tick();

        update(dt);
        render();

        glfwSwapBuffers(window_);
        glfwPollEvents();
    }
}

// The frame's system schedule. Each system is a free function over the
// registry (see game/systems.hpp); this ordered list IS the schedule, and it
// mirrors the original update() flow exactly.
void Engine::update(float dt) {
    input_.poll(window_);
    if (input_.pressed(Action::Quit)) {
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    }

    if (input_.pressed(Action::Save)) {
        log::info(save_game(save_path(), capture_save()) ? "game saved (F5)"
                                                         : "save failed");
    }
    if (input_.pressed(Action::Load)) {
        SaveState s;
        if (load_game(save_path(), s)) {
            apply_save(s);
            log::info("game loaded (F9)");
        } else {
            log::warn("load failed (no save yet?)");
        }
    }

    systems::look_system(input_, registry_, player_entity_);
    systems::player_controller_system(input_, registry_, player_entity_, dt);
    systems::physics_system(registry_, player_entity_, world_, dt);
    systems::camera_follow_system(registry_, player_entity_);
    systems::hotbar_system(input_, registry_, player_entity_);
    systems::block_edit_system(input_, registry_, player_entity_, world_, events_, dt);
    systems::respawn_system(input_, registry_, player_entity_, events_);

    int pcx = 0, pcz = 0;
    const StreamStats ss = systems::streaming_system(
        registry_, player_entity_, world_, gen_,
        kGenRadius, kRenderRadius, kLod0Radius, kUnloadRadius,
        kGenBudget, kMeshBudget, pool_, pcx, pcz);

    // Drain this frame's gameplay events. The Engine is the demo consumer
    // (just logs); sound/particles/scripting will subscribe here later.
    for (const Event& e : events_.events()) {
        switch (e.type) {
            case EventType::BlockBroken:
                log::info("event: block broken at (%d,%d,%d)", e.pos.x, e.pos.y, e.pos.z);
                scripting_->on_block_broken(e.pos.x, e.pos.y, e.pos.z);
                break;
            case EventType::BlockPlaced:
                log::info("event: block placed at (%d,%d,%d)", e.pos.x, e.pos.y, e.pos.z);
                break;
            case EventType::PlayerDied:
                log::info("event: player died");
                break;
            case EventType::PlayerRespawned:
                log::info("event: player respawned");
                break;
        }
    }
    events_.clear();

    // Periodic debug print so you can see the world working.
    stats_t_ += dt;
    if (stats_t_ > 1.0) {
        log::info("player chunk (%d,%d)  loaded=%zu  +gen=%d  +mesh=%d  -unload=%d",
                  pcx, pcz, world_.chunks.size(),
                  ss.generated, ss.meshed, ss.unloaded);
        stats_t_ = 0.0;
    }
}

void Engine::render() {
    // Fetch the player's components and hand the Renderer a read-only view.
    const Camera& cam = registry_.get<Camera>(player_entity_);
    const Hotbar& hotbar = registry_.get<Hotbar>(player_entity_);
    const Player& player = registry_.get<Player>(player_entity_);
    const MiningState& mining = registry_.get<MiningState>(player_entity_);

    glfwGetFramebufferSize(window_, &fb_w_, &fb_h_);

    RenderView view;
    view.fb_w = fb_w_;
    view.fb_h = fb_h_;
    view.render_radius = kRenderRadius;
    view.cam = &cam;
    view.world = &world_;
    view.hotbar = &hotbar;
    view.player = &player;
    view.mining = &mining;

    renderer_.draw(view);

#ifdef LEWS_EDITOR
    // Debug overlay drawn on top of the world/HUD. Read-only stats, so it
    // works fine even with the cursor captured for mouse-look.
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    {
        const PlayerControl& ctrl = registry_.get<PlayerControl>(player_entity_);
        ImGui::Begin("lews debug");
        ImGui::Text("FPS: %.1f (%.2f ms)", ImGui::GetIO().Framerate,
                    1000.0f / ImGui::GetIO().Framerate);
        ImGui::Text("camera: %.1f %.1f %.1f", cam.pos.x, cam.pos.y, cam.pos.z);
        ImGui::Text("mode: %s", ctrl.fly_mode ? "fly" : "walk");
        ImGui::Text("health: %.1f / %.1f", player.health, player.max_health);
        ImGui::Text("chunks loaded: %zu", world_.chunks.size());
        ImGui::Text("edited chunks: %zu", world_.edits.size());
        ImGui::End();
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#endif
}

SaveState Engine::capture_save() {
    SaveState s;
    s.seed = seed_;
    s.camera = registry_.get<Camera>(player_entity_);
    s.player = registry_.get<Player>(player_entity_);
    s.hotbar = registry_.get<Hotbar>(player_entity_);
    s.fly_mode = registry_.get<PlayerControl>(player_entity_).fly_mode;
    s.edits = world_.edits;
    return s;
}

void Engine::apply_save(const SaveState& s) {
    seed_ = s.seed;
    gen_ = WorldGen(s.seed);
    destroy_world(world_);          // drop loaded chunks; they'll regenerate
    world_.edits = s.edits;         // ...with these edits applied on top
    registry_.get<Camera>(player_entity_) = s.camera;
    registry_.get<Player>(player_entity_) = s.player;
    registry_.get<Hotbar>(player_entity_) = s.hotbar;
    registry_.get<PlayerControl>(player_entity_).fly_mode = s.fly_mode;
}

void Engine::shutdown() {
    if (shut_down_) return;
    shut_down_ = true;

#ifdef LEWS_EDITOR
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
#endif

    renderer_.shutdown();
    destroy_world(world_);

    if (window_) glfwDestroyWindow(window_);
    glfwTerminate();
}

}  // namespace lews
