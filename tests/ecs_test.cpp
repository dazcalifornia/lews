// Unit test for the sparse-set ECS (core/ecs.hpp). Built as the `ecs_test`
// target and run via CTest. No GL/GLFW — pure data-structure checks.

#include "core/ecs.hpp"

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
    using namespace lews;

    struct Pos { int x, y; };
    struct Vel { int dx; };

    Registry r;

    // create / alive / size
    Entity a = r.create();
    Entity b = r.create();
    Entity c = r.create();
    CHECK(r.size() == 3);
    CHECK(r.alive(a) && r.alive(b) && r.alive(c));
    CHECK(!r.alive(kNullEntity));

    // add / has / get
    r.add<Pos>(a) = {1, 2};
    r.add<Vel>(a) = {10};
    r.add<Pos>(b) = {3, 4};
    CHECK(r.has<Pos>(a) && r.has<Vel>(a));
    CHECK(r.has<Pos>(b) && !r.has<Vel>(b));
    CHECK(!r.has<Pos>(c));
    CHECK(r.get<Pos>(a).x == 1 && r.get<Pos>(a).y == 2);
    CHECK(r.get<Vel>(a).dx == 10);

    // try_get
    CHECK(r.try_get<Pos>(a) != nullptr);
    CHECK(r.try_get<Vel>(b) == nullptr);

    // single-component view
    int pos_count = 0;
    r.view<Pos>([&](Entity, Pos&) { ++pos_count; });
    CHECK(pos_count == 2);

    // multi-component view (only `a` has both Pos and Vel)
    int both = 0;
    r.view<Pos, Vel>([&](Entity e, Pos& p, Vel& v) {
        ++both;
        CHECK(e == a);
        CHECK(p.x == 1);
        CHECK(v.dx == 10);
    });
    CHECK(both == 1);

    // mutation through a view sticks
    r.view<Pos>([&](Entity, Pos& p) { p.x += 100; });
    CHECK(r.get<Pos>(a).x == 101);

    // remove a single component
    r.remove<Pos>(a);
    CHECK(!r.has<Pos>(a));
    CHECK(r.has<Vel>(a));

    // destroy + generation-based stale-handle rejection + index reuse
    const u32 b_index = b.index();
    r.destroy(b);
    CHECK(!r.alive(b));
    CHECK(r.size() == 2);
    CHECK(!r.has<Pos>(b));  // components cleaned up on destroy

    Entity d = r.create();             // should recycle b's slot
    CHECK(d.index() == b_index);       // same index...
    CHECK(d.generation() != b.generation());  // ...new generation
    CHECK(r.alive(d));
    CHECK(!r.alive(b));                 // old handle stays dead
    CHECK(!r.has<Pos>(d));             // fresh entity has no stale components

    if (g_fail == 0) {
        std::printf("ecs_test: all checks passed\n");
    }
    return g_fail == 0 ? 0 : 1;
}
