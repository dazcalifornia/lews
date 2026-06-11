#pragma once

#include <sol/sol.hpp>

#include <functional>
#include <string>

namespace lews {

// ---------------------------------------------------------------------------
// Scripting (Lua via sol2)
// ---------------------------------------------------------------------------
//
// Owns a Lua state and exposes a small, safe `lews.*` API to scripts. The host
// (Engine) wires the world-touching callbacks (set_block/get_block) so this
// module stays free of world/GL dependencies — which also makes it unit
// testable without a window.
//
// Scripts can also define global hook functions (e.g. on_block_broken) that the
// engine invokes in response to events — that's the point of doing the ECS
// first: there's stable state for scripts to react to.
class Scripting {
public:
    Scripting();

    bool run_file(const std::string& path);
    bool run_string(const std::string& code);

    // Invoke the script's `on_block_broken(x,y,z)` hook, if it defined one.
    void on_block_broken(int x, int y, int z);

    // Host-supplied world hooks (set by the Engine). Left null in tests.
    std::function<void(int, int, int, int)> set_block;  // x, y, z, type
    std::function<int(int, int, int)>       get_block;  // x, y, z -> type

private:
    void bind_api();

    sol::state lua_;
};

}  // namespace lews
