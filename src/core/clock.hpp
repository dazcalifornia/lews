#pragma once

#include "core/types.hpp"

#include <chrono>

namespace lews {

// ---------------------------------------------------------------------------
// FrameClock
// ---------------------------------------------------------------------------
// Monotonic per-frame timer. tick() returns the seconds elapsed since the
// previous tick(). Uses std::chrono so timing carries no GLFW/GL dependency —
// the Engine's loop owns time, not the windowing layer.

class FrameClock {
public:
    FrameClock() : last_(SteadyClock::now()) {}

    f32 tick() {
        const auto now = SteadyClock::now();
        const std::chrono::duration<f32> dt = now - last_;
        last_ = now;
        return dt.count();
    }

private:
    using SteadyClock = std::chrono::steady_clock;
    SteadyClock::time_point last_;
};

}  // namespace lews
