#pragma once

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace lews {

// ---------------------------------------------------------------------------
// Input mapping
// ---------------------------------------------------------------------------
//
// Systems query high-level Actions ("MoveForward", "Mine") instead of raw GLFW
// keys, so rebinding is a table change and the gameplay code never mentions a
// key code. Input::poll() snapshots every action's state once per frame, which
// also gives free rising-edge detection (pressed()) — no more per-component
// "was this held last frame" bookkeeping.

enum class Action : int {
    MoveForward, MoveBack, MoveLeft, MoveRight,
    Up, Down, Sprint,
    ToggleFly, Respawn, Quit,
    Save, Load,
    Mine, Place,
    Hotbar1, Hotbar2, Hotbar3, Hotbar4, Hotbar5,
    Hotbar6, Hotbar7, Hotbar8, Hotbar9,
    Count
};

class Input {
public:
    Input() {
        // Default bindings. Swap these for a config-driven table later.
        bind(Action::MoveForward, GLFW_KEY_W);
        bind(Action::MoveBack,    GLFW_KEY_S);
        bind(Action::MoveLeft,    GLFW_KEY_A);
        bind(Action::MoveRight,   GLFW_KEY_D);
        bind(Action::Up,          GLFW_KEY_SPACE);
        bind(Action::Down,        GLFW_KEY_LEFT_CONTROL);
        bind(Action::Sprint,      GLFW_KEY_LEFT_SHIFT);
        bind(Action::ToggleFly,   GLFW_KEY_F);
        bind(Action::Respawn,     GLFW_KEY_R);
        bind(Action::Quit,        GLFW_KEY_ESCAPE);
        bind(Action::Save,        GLFW_KEY_F5);
        bind(Action::Load,        GLFW_KEY_F9);
        bind_mouse(Action::Mine,  GLFW_MOUSE_BUTTON_LEFT);
        bind_mouse(Action::Place, GLFW_MOUSE_BUTTON_RIGHT);
        for (int i = 0; i < 9; ++i) {
            bind(static_cast<Action>(static_cast<int>(Action::Hotbar1) + i),
                 GLFW_KEY_1 + i);
        }
    }

    // Snapshot every action + mouse delta for this frame.
    void poll(GLFWwindow* w) {
        for (int i = 0; i < kCount; ++i) {
            prev_[i] = down_[i];
            const Binding& b = bindings_[i];
            down_[i] = b.mouse ? (glfwGetMouseButton(w, b.code) == GLFW_PRESS)
                               : (glfwGetKey(w, b.code) == GLFW_PRESS);
        }
        double x, y;
        glfwGetCursorPos(w, &x, &y);
        if (!has_prev_) {
            last_x_ = x; last_y_ = y; has_prev_ = true;
            mdx_ = mdy_ = 0.0f;
        } else {
            mdx_ = static_cast<float>(x - last_x_);
            mdy_ = static_cast<float>(y - last_y_);
            last_x_ = x; last_y_ = y;
        }
    }

    bool held(Action a) const { return down_[idx(a)]; }
    bool pressed(Action a) const { return down_[idx(a)] && !prev_[idx(a)]; }   // rising edge
    bool released(Action a) const { return !down_[idx(a)] && prev_[idx(a)]; }

    float mouse_dx() const { return mdx_; }
    float mouse_dy() const { return mdy_; }

    void bind(Action a, int key) { bindings_[idx(a)] = {false, key}; }
    void bind_mouse(Action a, int button) { bindings_[idx(a)] = {true, button}; }

private:
    static constexpr int kCount = static_cast<int>(Action::Count);
    static int idx(Action a) { return static_cast<int>(a); }

    struct Binding { bool mouse = false; int code = -1; };

    Binding bindings_[kCount];
    bool down_[kCount] = {};
    bool prev_[kCount] = {};
    float mdx_ = 0.0f, mdy_ = 0.0f;
    double last_x_ = 0.0, last_y_ = 0.0;
    bool has_prev_ = false;
};

}  // namespace lews
