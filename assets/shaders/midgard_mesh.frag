#version 410 core
in float v_shade;
in vec3  v_normal;
in vec2  v_uv;

uniform vec3 u_color;
uniform vec3 u_light_dir;       // direction light travels (normalized)
uniform int  u_use_face_palette;  // 1 = color box faces by id (orientation aid)
uniform float u_alpha;          // 1 = opaque; <1 for translucent skill effects

out vec4 frag_color;

void main() {
    float diffuse = max(dot(normalize(v_normal), -normalize(u_light_dir)), 0.0);
    float light = 0.45 + 0.55 * diffuse;

    vec3 base = u_color;
    if (u_use_face_palette == 1) {
        // Face id is baked into v_uv.x by build_unit_box(): order matches
        // +X, -X, +Y, -Y, +Z, -Z. +Z is "front" (the heading direction).
        vec3 pal[6] = vec3[6](
            vec3(0.95, 0.85, 0.20),  // +X  right  (yellow)
            vec3(0.20, 0.80, 0.30),  // -X  left   (green)
            vec3(0.95, 0.95, 0.95),  // +Y  top    (white)
            vec3(0.25, 0.25, 0.30),  // -Y  bottom (dark)
            vec3(0.95, 0.30, 0.20),  // +Z  front  (red)
            vec3(0.20, 0.40, 0.95)); // -Z  back   (blue)
        int id = int(v_uv.x + 0.5);
        base = pal[id] * u_color;
    }

    frag_color = vec4(base * v_shade * light, u_alpha);
}
