# lews — Engine Evolution Brief

A paste-ready engineering brief for evolving **lews** from a single-loop voxel
demo into a layered game engine, without ever breaking the game that already
runs. Hand this (or one phase of it) to a capable AI coding assistant.

---

## 0. Where lews is right now

A Minecraft-style voxel game in **C++17**, **GLFW + OpenGL 4.1 core**, **glm**,
with **FastNoiseLite** vendored in `external/`. Builds with the CMake at the
repo root (`cmake -S . -B build && cmake --build build` → `build/lews`).

Current source layout (after the Phase 1 / item 1 refactor):

```
src/
├── main.cpp        # thin entry point: construct Engine, init(), run()
├── engine.hpp/.cpp # Engine owns window/context, GPU resources, game state,
│                   #   and the frame loop split into init/update/render/shutdown
├── render/  gfx.hpp (shader compile/link + Vertex), hud.hpp (2D quad UI)
├── world/   world.hpp (Chunk/World, gen, meshing, streaming), raycast.hpp
└── game/    camera.hpp (Euler camera + input), player.hpp (AABB physics, hotbar)
```

What works today and **must keep working** through every step (the
"do-not-break" set):

- **Terrain generation** — 3 stacked FastNoiseLite sources (heightmap FBM,
  low-freq amplitude, 3D cave noise) + deterministic tree placement.
- **Chunk streaming** — sparse `unordered_map` of 16×64×16 chunks, ring-expanding
  generate/mesh/unload with per-frame budgets and LOD0/LOD1.
- **Greedy-ish face meshing** — emits only faces whose neighbour (across chunk
  borders) is air; baked face shade + atlas UVs + normals.
- **Two movement modes** — fly (free camera) and walk (AABB-vs-voxel collision,
  gravity, jump, sprint, fall damage), toggled with `F`.
- **Block editing** — Amanatides–Woo voxel raycast; hold LMB to mine
  (hardness-scaled), RMB to place; placement refused if it would suffocate.
- **HUD** — crosshair, 9-slot hotbar with block icons, health bar, mining bar.
- **Held-block view** — rotating cube in the corner showing the selected block.
- **Procedural texture atlas** — 9 tiles generated at startup, NEAREST filtered.

Hard platform constraints:

- macOS / Apple Silicon. **OpenGL 4.1 core only** (last version Apple ships).
- Portable C++17, **no Apple-only APIs** in engine code.
- Keep building clean under `-Wall -Wextra -Wpedantic`.

---

## 1. Constraints & conventions for every step

1. **Do not break the do-not-break set above.** A refactor that "cleans up" by
   deleting the voxel world, changing terrain output, or altering controls is a
   failure, even if it compiles. After each item the game must run and play
   identically (unless the item is explicitly a behaviour change).
2. **Checkpoint after each phase.** Do one item, build, confirm it runs, then
   stop for review before the next. Do not run all phases in one shot.
3. **Mark migration paths with `// LEWS_TODO(tag)`** so they're greppable:
   - `LEWS_TODO(metal)` — OpenGL calls that a future Metal backend replaces.
   - `LEWS_TODO(renderer)` — code to fold into the Renderer (Phase 2).
   - `LEWS_TODO(ecs)` — state/logic to move into the ECS (Phase 1).
   `grep -rn LEWS_TODO src` is the migration to-do list.
4. **Phase order is ECS → Renderer → Systems** — the order real engines grew.
   Scripting/editor/save need a stable ECS to bind to, so they come last.
5. **One commit per item**, message referencing the phase/item.

---

## Phase 1 — Foundation & ECS

> Goal: a stable data model. Game state stops being loose locals and becomes
> entities + components driven by ordered systems.

**Item 1 — Engine class + directory layout.** ✅ *Done.*
Extract everything from `main()` into `lews::Engine` (init/run/update/render/
shutdown); split headers into `render/`, `world/`, `game/`; `src` on the include
path. Behaviour byte-for-byte identical.

**Item 2 — Core layer (`src/core/`).** Add the spine the rest leans on:
`types.hpp` (fixed-width aliases, `Entity` id type), a tiny `Log` (replace the
scattered `printf/fprintf`), a `Clock`/frame-timer, and an assert macro. No
behaviour change — just route existing prints through `Log`.

**Item 3 — ECS registry.** A minimal sparse-set ECS: `Entity` =
index+generation, type-erased component pools, and `view<A,B>()` iteration. Keep
it ~300 lines and dependency-free (this is a learning codebase); document why,
and leave a `LEWS_TODO` noting EnTT as a drop-in if perf demands it later. Ship
with a unit test that creates/destroys entities and iterates a view.

**Item 4 — Port state to components.** Define `Transform`, `CameraComp`,
`PlayerPhysics`, `Health`, `HotbarComp`, `MiningState`. Create one player
entity in `Engine::init()` holding these. `Engine`'s loop reads/writes the
components instead of the old members. Terrain, streaming, rendering output
unchanged.

**Item 5 — System scheduler.** Turn `update()` into an explicit ordered list of
systems over the registry: `InputSystem → PlayerControllerSystem →
PhysicsSystem → CameraSystem → BlockEditSystem → StreamingSystem`. Each system
is a free function/struct taking `(Registry&, World&, Input&, float dt)`.
`update()` becomes the schedule that runs them. Same gameplay, now data-driven.

*Checkpoint: ECS in place, game plays identically.*

---

## Phase 2 — Renderer

> Goal: rendering becomes a subsystem with its own abstractions, so the Engine
> orchestrates and a future Metal backend has a seam to slot behind.

**Item 6 — Renderer class (`src/render/renderer.*`).** Move the three draw
passes (world chunks, held block, HUD) and all GL device state out of
`Engine::render()`. Move the four GLSL sources and `create_atlas()` out of
`engine.cpp` into `render/`. Engine calls `renderer.draw(frame_view)`.

**Item 7 — Shader / Material abstraction.** Wrap program build + uniform
location caching in a `Shader` type; a `Material` binds a shader + its uniforms
+ textures. The world, held-block, and HUD shaders become three materials.
Tag every GL entry point here `LEWS_TODO(metal)`.

**Item 8 — Mesh / GpuBuffer abstraction.** A `Mesh` owns VAO/VBO/EBO and the
attribute layout (currently duplicated in `upload_chunk_mesh`, the held-block
setup, and the HUD). Chunk meshes, the held cube, and HUD quads all go through
it. RAII handles replace manual `glDelete*`.

**Item 9 — Frustum culling.** Replace the Chebyshev-distance chunk cull with a
real view-frustum test built from the camera's view-proj. Visible draw count
should drop noticeably when looking at the horizon; nothing visual changes.

**Item 10 — Decouple meshing from GL (threading seam).** Split chunk meshing
into a pure CPU step (produces `vector<Vertex>` + indices, no GL) and a
main-thread upload step. Run the CPU step on a small job pool so streaming stops
stalling the frame. Keep all GL calls on the main thread.

*Checkpoint: Renderer is self-contained; `grep LEWS_TODO(metal)` lists the full
Metal port surface.*

---

## Phase 3 — Systems & gameplay

> Goal: the features that only make sense once data and rendering are stable.

**Item 11 — Asset/resource system.** Handle-based registry for textures and
shaders, with shader **hot-reload** (re-read source on file change, rebuild
program, keep the game running). Atlas becomes an asset.

**Item 12 — Input mapping & events.** An `Input` snapshot per frame plus an
action-binding table (e.g. `Action::Jump → Space`) so systems query actions, not
raw GLFW keys. Add a small event queue (block-broken, player-died) systems can
subscribe to.

**Item 13 — Save / load.** Persist only chunk *deltas* over the deterministic
generator (player-edited blocks) plus player/inventory state. Load restores a
world that regenerates untouched chunks and replays edits.

**Item 14 — Scripting (Lua via sol2).** Bind the ECS and a safe slice of the
world API to Lua. Define block behaviours and spawn rules in scripts. This is
*why* the ECS came first — scripts bind to stable component types.

**Item 15 — Debug/editor overlay (Dear ImGui).** Entity inspector, frame
profiler, world/streaming stats, and live tuning of generation parameters.
Gated behind a `-DLEWS_EDITOR` build flag so release builds stay lean.

*Checkpoint: lews is a layered engine — core / ecs / render / world / game /
script — with a running voxel game on top.*

---

## Parallel track — Metal migration (when ready)

Not a phase; a sweep enabled by the markers. After Phase 2 stabilises the
Renderer, `grep -rn "LEWS_TODO(metal)" src` enumerates every GL touch point
(context creation, shader build, buffer/texture upload, draw calls). Introduce a
`GfxBackend` interface behind the Renderer, implement `MetalBackend` alongside
`GlBackend`, and select at startup. The game, ECS, and world code never learn
which backend is live.
