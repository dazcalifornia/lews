#pragma once

#include "core/log.hpp"
#include "core/types.hpp"
#include "render/shader.hpp"

#include <OpenGL/gl3.h>

#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace lews {

// Opaque handles into the Assets registry. value 0 = invalid.
struct ShaderHandle  { u32 value = 0; bool valid() const { return value != 0; } };
struct TextureHandle { u32 value = 0; bool valid() const { return value != 0; } };

// ---------------------------------------------------------------------------
// Assets
// ---------------------------------------------------------------------------
// Handle-based registry for GPU resources. Shaders are loaded from files and
// can be hot-reloaded: reload_changed() restats the source files and rebuilds
// any whose timestamp moved (keeping the old program if the new one fails to
// compile, so a typo in a shader never crashes the game).
//
// Textures are registered by the renderer (the atlas is generated
// procedurally) and owned here so shutdown() frees them.
//
// LEWS_TODO(metal): the file->Shader pipeline becomes file->MTLLibrary; the
// handle API stays the same.
class Assets {
public:
    // Load a shader from a vertex + fragment file. Returns an invalid handle
    // (and logs) if either file is missing or fails to compile.
    ShaderHandle load_shader(const std::string& vert_path, const std::string& frag_path) {
        std::string vsrc, fsrc;
        if (!read_file(vert_path, vsrc) || !read_file(frag_path, fsrc)) {
            log::error("shader load failed: %s / %s", vert_path.c_str(), frag_path.c_str());
            return {};
        }
        ShaderEntry e;
        e.vert_path = vert_path;
        e.frag_path = frag_path;
        e.vert_time = file_time(vert_path);
        e.frag_time = file_time(frag_path);
        if (!e.shader.build(vsrc.c_str(), fsrc.c_str())) {
            log::error("shader compile failed: %s / %s", vert_path.c_str(), frag_path.c_str());
            return {};
        }
        shaders_.push_back(std::move(e));
        return ShaderHandle{static_cast<u32>(shaders_.size())};  // index + 1
    }

    Shader& shader(ShaderHandle h) { return shaders_[h.value - 1].shader; }

    // Take ownership of an already-created GL texture (deleted on shutdown).
    TextureHandle add_texture(GLuint tex) {
        textures_.push_back(tex);
        return TextureHandle{static_cast<u32>(textures_.size())};  // index + 1
    }

    GLuint texture(TextureHandle h) const { return textures_[h.value - 1]; }

    // Restat every shader's source files; rebuild the ones that changed.
    void reload_changed() {
        for (ShaderEntry& e : shaders_) {
            const auto vt = file_time(e.vert_path);
            const auto ft = file_time(e.frag_path);
            if (vt == e.vert_time && ft == e.frag_time) continue;
            e.vert_time = vt;
            e.frag_time = ft;

            std::string vsrc, fsrc;
            if (!read_file(e.vert_path, vsrc) || !read_file(e.frag_path, fsrc)) continue;

            Shader rebuilt;
            if (rebuilt.build(vsrc.c_str(), fsrc.c_str())) {
                e.shader = std::move(rebuilt);  // swap in only on success
                log::info("reloaded shader: %s", e.frag_path.c_str());
            } else {
                log::warn("hot-reload compile failed, keeping old: %s", e.frag_path.c_str());
            }
        }
    }

    void shutdown() {
        for (GLuint t : textures_) {
            if (t) glDeleteTextures(1, &t);
        }
        textures_.clear();
        for (ShaderEntry& e : shaders_) e.shader.destroy();
        shaders_.clear();
    }

private:
    struct ShaderEntry {
        Shader shader;
        std::string vert_path, frag_path;
        std::filesystem::file_time_type vert_time{}, frag_time{};
    };

    static bool read_file(const std::string& path, std::string& out) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::ostringstream ss;
        ss << f.rdbuf();
        out = ss.str();
        return true;
    }

    static std::filesystem::file_time_type file_time(const std::string& path) {
        std::error_code ec;
        auto t = std::filesystem::last_write_time(path, ec);
        return ec ? std::filesystem::file_time_type{} : t;
    }

    std::deque<ShaderEntry> shaders_;  // deque: stable refs as more are loaded
    std::vector<GLuint> textures_;
};

}  // namespace lews
