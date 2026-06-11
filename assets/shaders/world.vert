#version 410 core
layout(location = 0) in vec3  a_pos;
layout(location = 1) in vec2  a_uv;
layout(location = 2) in float a_shade;
layout(location = 3) in vec3  a_normal;

uniform mat4 u_vp;
uniform vec3 u_chunk_origin;

out vec2  v_uv;
out float v_shade;
out vec3  v_normal;

void main() {
    v_uv = a_uv;
    v_shade = a_shade;
    v_normal = a_normal;
    gl_Position = u_vp * vec4(a_pos + u_chunk_origin, 1.0);
}
