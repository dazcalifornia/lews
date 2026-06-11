// Round-trips a SaveState through save_game/load_game and checks every field
// survives. Pure logic — no GL/GLFW calls are made (only headers are pulled in).

#include "game/save.hpp"

#include <cstdio>
#include <string>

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
    using namespace lews;

    SaveState out;
    out.seed = 4242;
    out.fly_mode = false;
    out.camera.pos = {12.5f, 70.0f, -8.0f};
    out.camera.yaw = 1.5f;
    out.camera.pitch = -0.3f;
    out.player.pos = {12.5f, 68.0f, -8.0f};
    out.player.health = 13.5f;
    out.hotbar.selected = 4;
    out.hotbar.slots[4] = 5;
    out.edits[{0, 0}][100] = 3;
    out.edits[{0, 0}][250] = 0;     // a removed block
    out.edits[{-1, 2}][4096] = 7;

    const std::string path = "/tmp/lews_save_test.dat";
    CHECK(save_game(path, out));

    SaveState in;
    CHECK(load_game(path, in));

    CHECK(in.seed == 4242);
    CHECK(in.fly_mode == false);
    CHECK(in.camera.pos.x == 12.5f && in.camera.pos.y == 70.0f);
    CHECK(in.camera.yaw == 1.5f && in.camera.pitch == -0.3f);
    CHECK(in.player.health == 13.5f);
    CHECK(in.hotbar.selected == 4);
    CHECK(in.hotbar.slots[4] == 5);
    CHECK(in.edits.size() == 2);
    CHECK((in.edits[{0, 0}].size() == 2));
    CHECK((in.edits[{0, 0}][100] == 3));
    CHECK((in.edits[{0, 0}][250] == 0));
    CHECK((in.edits[{-1, 2}][4096] == 7));

    // A missing file must fail cleanly, not crash.
    SaveState dummy;
    CHECK(!load_game("/tmp/does_not_exist_lews.dat", dummy));

    if (g_fail == 0) std::printf("save_test: round-trip OK\n");
    return g_fail == 0 ? 0 : 1;
}
