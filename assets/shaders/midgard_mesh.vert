#version 410 core
layout(location = 0) in vec3  a_pos;
layout(location = 1) in vec2  a_uv;
layout(location = 2) in float a_shade;
layout(location = 3) in vec3  a_normal;

uniform mat4 u_mvp;
uniform mat4 u_model;

out float v_shade;
out vec3  v_normal;
out vec2  v_uv;

void main() {
    v_shade = a_shade;
    v_normal = mat3(u_model) * a_normal;
    v_uv = a_uv;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
