cmake_minimum_required(VERSION 3.16)
project(lews CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew")

find_package(glfw3 3.3 REQUIRED)
find_package(glm REQUIRED)
find_package(OpenGL REQUIRED)

# --- vendored Lua (static lib) -------------------------------------------
# Compile the Lua 5.4 sources in external/lua, minus the standalone
# interpreter/compiler entry points (lua.c / luac.c have their own main()).
file(GLOB LUA_SOURCES ${CMAKE_SOURCE_DIR}/external/lua/*.c)
list(REMOVE_ITEM LUA_SOURCES
    ${CMAKE_SOURCE_DIR}/external/lua/lua.c
    ${CMAKE_SOURCE_DIR}/external/lua/luac.c)
add_library(lua_static STATIC ${LUA_SOURCES})
target_compile_definitions(lua_static PUBLIC LUA_USE_MACOSX)
target_include_directories(lua_static SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/external/lua)

# --- game ----------------------------------------------------------------
add_executable(lews
    src/main.cpp
    src/engine.cpp
    src/render/renderer.cpp
    src/game/systems.cpp
    src/game/scripting.cpp)

target_compile_options(lews PRIVATE -Wall -Wextra -Wpedantic)
# LEWS_ASSET_DIR is the absolute path to assets/, baked in so dev builds find
# shaders/scripts regardless of the working directory.
target_compile_definitions(lews PRIVATE
    GL_SILENCE_DEPRECATION
    LEWS_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
target_include_directories(lews PRIVATE src)
# external holds vendored third-party headers (FastNoiseLite, sol2) — mark it
# SYSTEM so their warnings don't drown out ours.
target_include_directories(lews SYSTEM PRIVATE external)
target_link_libraries(lews PRIVATE glfw glm::glm OpenGL::GL lua_static)

# --- optional Dear ImGui debug overlay -----------------------------------
# Off by default so release builds stay lean: -DLEWS_EDITOR=ON to enable.
option(LEWS_EDITOR "Build with the Dear ImGui debug overlay" OFF)
if(LEWS_EDITOR)
    add_library(imgui_static STATIC
        external/imgui/imgui.cpp
        external/imgui/imgui_draw.cpp
        external/imgui/imgui_tables.cpp
        external/imgui/imgui_widgets.cpp
        external/imgui/backends/imgui_impl_glfw.cpp
        external/imgui/backends/imgui_impl_opengl3.cpp)
    target_include_directories(imgui_static SYSTEM PUBLIC
        external/imgui external/imgui/backends)
    target_compile_definitions(imgui_static PUBLIC GL_SILENCE_DEPRECATION)
    target_link_libraries(imgui_static PUBLIC glfw OpenGL::GL)

    target_compile_definitions(lews PRIVATE LEWS_EDITOR)
    target_link_libraries(lews PRIVATE imgui_static)
endif()

# --- midgard (Ragnarok-like isometric prototype) -------------------------
# Reuses the engine (core/, ECS, render abstractions) with its own loop.
add_executable(midgard
    midgard/main.cpp
    midgard/app.cpp)
target_compile_options(midgard PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(midgard PRIVATE
    GL_SILENCE_DEPRECATION
    LEWS_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
target_include_directories(midgard PRIVATE src midgard)
target_include_directories(midgard SYSTEM PRIVATE external)
target_link_libraries(midgard PRIVATE glfw glm::glm OpenGL::GL)

# --- tests ---------------------------------------------------------------
# Run via CTest: `ctest --test-dir build`.
enable_testing()

add_executable(ecs_test tests/ecs_test.cpp)
target_compile_options(ecs_test PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(ecs_test PRIVATE src external)
add_test(NAME ecs_test COMMAND ecs_test)

add_executable(asset_test tests/asset_test.cpp)
target_compile_options(asset_test PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(asset_test PRIVATE LEWS_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
add_test(NAME asset_test COMMAND asset_test)

# save_test pulls in world.hpp (which includes GL/GLFW headers) but calls no GL;
# link glm/glfw/GL so the headers resolve.
add_executable(save_test tests/save_test.cpp)
target_compile_options(save_test PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(save_test PRIVATE GL_SILENCE_DEPRECATION)
target_include_directories(save_test PRIVATE src external)
target_link_libraries(save_test PRIVATE glfw glm::glm OpenGL::GL)
add_test(NAME save_test COMMAND save_test)

# script_test exercises the Lua + sol2 bindings (no GL/world).
add_executable(script_test tests/script_test.cpp src/game/scripting.cpp)
target_compile_options(script_test PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(script_test PRIVATE src)
target_include_directories(script_test SYSTEM PRIVATE external)
target_link_libraries(script_test PRIVATE lua_static)
add_test(NAME script_test COMMAND script_test)
