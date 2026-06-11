// Verifies the shader asset files exist and are readable at LEWS_ASSET_DIR —
// i.e. that the path baked in by CMake resolves and the files the Renderer
// loads at startup are actually there. No GL involved.

#include <cstdio>
#include <fstream>
#include <sstream>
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

static std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main() {
    const std::string dir = std::string(LEWS_ASSET_DIR) + "/shaders/";
    const char* files[] = {"world.vert", "world.frag", "held.vert", "held.frag"};

    for (const char* fn : files) {
        const std::string src = read_file(dir + fn);
        if (src.empty()) std::printf("missing or empty: %s%s\n", dir.c_str(), fn);
        CHECK(!src.empty());
        CHECK(src.find("#version") != std::string::npos);
    }

    if (g_fail == 0) std::printf("asset_test: all shader files present\n");
    return g_fail == 0 ? 0 : 1;
}
