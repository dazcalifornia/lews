#include "app.hpp"

#include <cstdlib>

// Entry point for the Midgard (Ragnarok-like) isometric prototype.
int main() {
    mid::App app;
    if (!app.init()) {
        return EXIT_FAILURE;
    }
    app.run();
    return EXIT_SUCCESS;
}
