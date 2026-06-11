#pragma once

#include "render/gfx.hpp"  // build_program

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <string>
#include <unordered_map>
#include <utility>

namespace lews {

// ---------------------------------------------------------------------------
// Shader
// ---------------------------------------------------------------------------
// Owns a GL shader program and caches uniform locations by name, so callers
// set uniforms by string without re-querying every frame. Move-only (RAII):
// the destructor deletes the program.
//
// Usage: build() once, use() to bind, then set_*() (which act on the currently
// bound program — GL 4.1 has no direct-state-access uniforms).
//
// LEWS_TODO(metal): a Metal backend replaces this with MTLRenderPipelineState
// + an argument buffer; the set_*() API can stay.
class Shader {
public:
    Shader() = default;
    ~Shader() { destroy(); }

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& o) noexcept { *this = std::move(o); }
    Shader& operator=(Shader&& o) noexcept {
        if (this != &o) {
            destroy();
            program_ = o.program_;
            locs_ = std::move(o.locs_);
            o.program_ = 0;
        }
        return *this;
    }

    bool build(const char* vert_src, const char* frag_src) {
        destroy();
        program_ = build_program(vert_src, frag_src);
        return program_ != 0;
    }

    void destroy() {
        if (program_) glDeleteProgram(program_);
        program_ = 0;
        locs_.clear();
    }

    void use() const { glUseProgram(program_); }
    GLuint id() const { return program_; }
    bool valid() const { return program_ != 0; }

    void set_int(const char* name, int v)             { glUniform1i(loc(name), v); }
    void set_float(const char* name, float v)         { glUniform1f(loc(name), v); }
    void set_vec3(const char* name, const glm::vec3& v) { glUniform3fv(loc(name), 1, glm::value_ptr(v)); }
    void set_mat4(const char* name, const glm::mat4& m) { glUniformMatrix4fv(loc(name), 1, GL_FALSE, glm::value_ptr(m)); }

private:
    GLint loc(const char* name) {
        auto it = locs_.find(name);
        if (it != locs_.end()) return it->second;
        const GLint l = glGetUniformLocation(program_, name);
        locs_.emplace(name, l);
        return l;
    }

    GLuint program_ = 0;
    std::unordered_map<std::string, GLint> locs_;
};

}  // namespace lews
