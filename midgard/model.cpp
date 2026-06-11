#include "model.hpp"

#include "core/log.hpp"

#define TINYOBJLOADER_IMPLEMENTATION
#include <tiny_obj_loader.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace mid {

namespace {

// A 1x1 white texture so untextured submeshes can use the same textured shader
// (color then comes purely from the material tint).
GLuint white_texture() {
    static GLuint tex = 0;
    if (tex == 0) {
        const unsigned char px[4] = {255, 255, 255, 255};
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    return tex;
}

GLuint load_texture(const std::string& path) {
    stbi_set_flip_vertically_on_load(1);  // OBJ uv origin is bottom-left
    int w = 0, h = 0, n = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!data) {
        lews::log::warn("texture not found: %s", path.c_str());
        return 0;
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    stbi_image_free(data);
    return tex;
}

std::string dir_of(const std::string& path) {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

}  // namespace

bool load_model(const std::string& path, Model& out) {
    tinyobj::ObjReaderConfig config;
    config.triangulate = true;
    config.mtl_search_path = dir_of(path);

    tinyobj::ObjReader reader;
    if (!reader.ParseFromFile(path, config)) {
        lews::log::error("model load failed: %s (%s)", path.c_str(),
                         reader.Error().c_str());
        return false;
    }

    const tinyobj::attrib_t& attrib = reader.GetAttrib();
    const std::vector<tinyobj::shape_t>& shapes = reader.GetShapes();
    const std::vector<tinyobj::material_t>& materials = reader.GetMaterials();
    const std::string dir = dir_of(path);

    // Expand triangles into per-material vertex lists (no index reuse — simple,
    // fine for prop-sized models).
    std::map<int, std::vector<lews::Vertex>> groups;
    for (const tinyobj::shape_t& shape : shapes) {
        size_t offset = 0;
        for (size_t fid = 0; fid < shape.mesh.num_face_vertices.size(); ++fid) {
            const int matid = fid < shape.mesh.material_ids.size()
                                  ? shape.mesh.material_ids[fid] : -1;
            lews::Vertex tri[3];
            for (int v = 0; v < 3; ++v) {
                const tinyobj::index_t idx = shape.mesh.indices[offset + v];
                lews::Vertex out_v{};
                out_v.pos = {attrib.vertices[3 * idx.vertex_index + 0],
                             attrib.vertices[3 * idx.vertex_index + 1],
                             attrib.vertices[3 * idx.vertex_index + 2]};
                if (idx.texcoord_index >= 0) {
                    out_v.uv = {attrib.texcoords[2 * idx.texcoord_index + 0],
                                attrib.texcoords[2 * idx.texcoord_index + 1]};
                }
                if (idx.normal_index >= 0) {
                    out_v.normal = {attrib.normals[3 * idx.normal_index + 0],
                                    attrib.normals[3 * idx.normal_index + 1],
                                    attrib.normals[3 * idx.normal_index + 2]};
                }
                out_v.shade = 1.0f;
                tri[v] = out_v;
            }
            // Compute a flat normal if the OBJ didn't provide one.
            if (attrib.normals.empty()) {
                const glm::vec3 n = glm::normalize(glm::cross(
                    tri[1].pos - tri[0].pos, tri[2].pos - tri[0].pos));
                tri[0].normal = tri[1].normal = tri[2].normal = n;
            }
            std::vector<lews::Vertex>& g = groups[matid];
            g.push_back(tri[0]);
            g.push_back(tri[1]);
            g.push_back(tri[2]);
            offset += 3;
        }
    }

    out.parts.clear();
    for (auto& [matid, verts] : groups) {
        SubMesh sm;
        std::vector<GLuint> indices(verts.size());
        for (GLuint i = 0; i < indices.size(); ++i) indices[i] = i;
        sm.mesh.upload(verts, indices);

        if (matid >= 0 && matid < static_cast<int>(materials.size())) {
            const tinyobj::material_t& m = materials[matid];
            sm.tint = {m.diffuse[0], m.diffuse[1], m.diffuse[2]};
            if (!m.diffuse_texname.empty()) {
                sm.texture = load_texture(dir + m.diffuse_texname);
            }
        }
        if (sm.texture == 0) sm.texture = white_texture();
        out.parts.push_back(std::move(sm));
    }

    lews::log::info("loaded model: %s (%zu parts)", path.c_str(), out.parts.size());
    return !out.parts.empty();
}

}  // namespace mid
