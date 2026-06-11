// Verifies the Lua + sol2 toolchain links and the lews.* bindings work:
// Lua can call into C++ (set_block) and read host data (get_block), and a
// syntax error is reported (false) rather than crashing. No GL/world needed.

#include "game/scripting.hpp"

#include <cstdio>

namespace {
int g_fail = 0;
}

#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++g_fail;                                                 \
        }                                                             \
    } while (0)

int main() {
    lews::Scripting s;

    int sum = -1, last_type = -1;
    s.set_block = [&](int x, int y, int z, int type) { sum = x + y + z; last_type = type; };
    s.get_block = [&](int, int, int) { return 42; };

    CHECK(s.run_string("return 1 + 1"));
    CHECK(s.run_string("lews.log('hello from script_test')"));

    // Lua -> C++ callback
    CHECK(s.run_string("lews.set_block(1, 2, 3, 7)"));
    CHECK(sum == 6);
    CHECK(last_type == 7);

    // C++ data -> Lua
    CHECK(s.run_string("assert(lews.get_block(0, 0, 0) == 42)"));

    // A bad script fails cleanly (returns false), no crash/throw escaping.
    CHECK(!s.run_string("this is not valid lua @@@"));

    if (g_fail == 0) std::printf("script_test: Lua bindings OK\n");
    return g_fail == 0 ? 0 : 1;
}
