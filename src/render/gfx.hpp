#pragma once

#include "core/log.hpp"

#include <OpenGL/gl3.h>
#include <glm/glm.hpp>

namespace lews {

struct Vertex {
    glm::vec3 pos;     // world (chunk-local) position
    glm::vec2 uv;      // atlas UV (already scaled into the atlas)
    float     shade;   // baked face-AO (subtle), multiplied into the texel
    glm::vec3 normal;  // face normal in world space, used for diffuse lighting
};

inline GLuint compile_shader(GLenum stage, const char* src) {
    GLuint id = glCreateShader(stage);
    glShaderSource(id, 1, &src, nullptr);
    glCompileShader(id);

    GLint ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char info_log[1024];
        glGetShaderInfoLog(id, sizeof(info_log), nullptr, info_log);
        log::error("shader compile failed (%s): %s",
                   stage == GL_VERTEX_SHADER ? "vert" : "frag", info_log);
        glDeleteShader(id);
        return 0;
    }
    return id;
}

inline GLuint build_program(const char* vert_src, const char* frag_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vert_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, frag_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char info_log[1024];
        glGetProgramInfoLog(prog, sizeof(info_log), nullptr, info_log);
        log::error("program link failed: %s", info_log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

}
