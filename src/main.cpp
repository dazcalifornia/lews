#include "engine.hpp"

#include <cstdlib>

// Entry point. All the real work lives in lews::Engine — main() just owns one,
// brings it up, and runs the loop. The Engine's destructor tears everything
// down (window, GPU resources, GLFW).
int main() {
    lews::Engine engine;
    if (!engine.init()) {
        return EXIT_FAILURE;
    }
    engine.run();
    return EXIT_SUCCESS;
}
