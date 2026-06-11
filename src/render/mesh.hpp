#pragma once

#include "render/gfx.hpp"  // Vertex

#include <OpenGL/gl3.h>

#include <cstddef>
#include <utility>
#include <vector>

namespace lews {

// ---------------------------------------------------------------------------
// Mesh
// ---------------------------------------------------------------------------
// RAII wrapper around a VAO + VBO + EBO for the standard Vertex layout
// (pos / uv / shade / normal). Replaces the hand-rolled buffer juggling that
// was duplicated across chunk upload and the held-block setup. Move-only; the
// destructor frees the GL handles (call sites need a current context at the
// point the Mesh dies — chunk unload and Renderer::shutdown both qualify).
//
// LEWS_TODO(metal): becomes MTLBuffer pair + a vertex descriptor.
class Mesh {
public:
    Mesh() = default;
    ~Mesh() { destroy(); }

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& o) noexcept { *this = std::move(o); }
    Mesh& operator=(Mesh&& o) noexcept {
        if (this != &o) {
            destroy();
            vao_ = o.vao_; vbo_ = o.vbo_; ebo_ = o.ebo_;
            index_count_ = o.index_count_;
            o.vao_ = o.vbo_ = o.ebo_ = 0;
            o.index_count_ = 0;
        }
        return *this;
    }

    // (Re)upload geometry. Allocates GL objects on first use and binds the
    // Vertex attribute layout once.
    void upload(const std::vector<Vertex>& verts,
                const std::vector<GLuint>& indices,
                GLenum usage = GL_STATIC_DRAW) {
        if (!vao_) {
            glGenVertexArrays(1, &vao_);
            glGenBuffers(1, &vbo_);
            glGenBuffers(1, &ebo_);
            glBindVertexArray(vao_);
            glBindBuffer(GL_ARRAY_BUFFER, vbo_);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
            setup_attribs();
        } else {
            glBindVertexArray(vao_);
            glBindBuffer(GL_ARRAY_BUFFER, vbo_);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
        }
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(verts.size() * sizeof(Vertex)),
                     verts.data(), usage);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(indices.size() * sizeof(GLuint)),
                     indices.data(), usage);
        index_count_ = static_cast<GLsizei>(indices.size());
        glBindVertexArray(0);
    }

    void draw() const {
        if (!vao_ || index_count_ == 0) return;
        glBindVertexArray(vao_);
        glDrawElements(GL_TRIANGLES, index_count_, GL_UNSIGNED_INT, nullptr);
    }

    void destroy() {
        if (vao_) glDeleteVertexArrays(1, &vao_);
        if (vbo_) glDeleteBuffers(1, &vbo_);
        if (ebo_) glDeleteBuffers(1, &ebo_);
        vao_ = vbo_ = ebo_ = 0;
        index_count_ = 0;
    }

    GLsizei index_count() const { return index_count_; }
    bool valid() const { return vao_ != 0; }

private:
    static void setup_attribs() {
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex, pos)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex, uv)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex, shade)));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                              reinterpret_cast<void*>(offsetof(Vertex, normal)));
    }

    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0;
    GLsizei index_count_ = 0;
};

}  // namespace lews
