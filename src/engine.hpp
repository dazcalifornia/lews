#pragma once

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "core/ecs.hpp"
#include "core/thread_pool.hpp"
#include "render/renderer.hpp"
#include "game/events.hpp"
#include "game/input.hpp"
#include "game/save.hpp"
#include "world/world.hpp"

#include <memory>

namespace lews {

class Scripting;  // sol2/Lua kept out of this header (heavy); see scripting.hpp

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------
//
// Owns the application lifecycle: the GLFW window + OpenGL context, the world
// and its streaming, the ECS registry holding all gameplay state, and the
// Renderer. The frame loop is init / update / render / shutdown.
//
//   update() runs the system schedule (game/systems.hpp).
//   render() fetches the player's components and hands the Renderer a view.
//
// Rendering itself lives entirely in lews::Renderer; the Engine only fetches
// state and orchestrates.
class Engine {
public:
    Engine();   // defined in .cpp (unique_ptr<Scripting> needs complete type)
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Bring up GLFW, the window/context, the Renderer and the world. Returns
    // false (after logging) on any fatal setup error.
    bool init();

    // Run the main loop until the window is asked to close.
    void run();

private:
    void update(float dt);
    void render();
    void shutdown();

    SaveState capture_save();        // snapshot current state for saving
    void apply_save(const SaveState& s);  // restore a loaded state

    // --- window / context -------------------------------------------------
    GLFWwindow* window_ = nullptr;
    int fb_w_ = 1;
    int fb_h_ = 1;
    bool shut_down_ = false;

    // --- subsystems -------------------------------------------------------
    Renderer renderer_;
    ThreadPool pool_;  // worker threads for off-main-thread chunk meshing
    int seed_ = 1337;  // world seed (persisted in saves)
    WorldGen gen_{1337};
    World world_;

    // --- game state (ECS) -------------------------------------------------
    // All gameplay state lives in the registry as components on a single
    // player entity. Systems (game/systems.hpp) read/write them.
    Registry registry_;
    Entity player_entity_;

    Input input_;        // per-frame action snapshot + mouse delta
    EventQueue events_;  // gameplay events drained each frame
    std::unique_ptr<Scripting> scripting_;  // Lua state (created in init)
    double stats_t_ = 0.0;

    // Streaming radii / budgets (in chunks). See stream_chunks() in world.hpp.
    static constexpr int kRenderRadius = 32;   // 32 chunks * 16 = 512 block view
    static constexpr int kLod0Radius   = 8;    // within this distance: full-res
    static constexpr int kGenRadius    = kRenderRadius + 1;
    static constexpr int kUnloadRadius = kGenRadius + 2;
    static constexpr int kGenBudget    = 20;   // chunks generated per frame max
    static constexpr int kMeshBudget   = 6;    // chunk meshes built per frame max
};

}  // namespace lews
