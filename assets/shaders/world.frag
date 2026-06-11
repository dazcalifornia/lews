#version 410 core
in vec2  v_uv;
in float v_shade;
in vec3  v_normal;

uniform sampler2D u_atlas;
uniform vec3  u_sun_dir;       // direction the light travels (normalized)
uniform vec3  u_sun_color;
uniform float u_ambient;       // base brightness in shadow

out vec4 frag_color;

void main() {
    vec3 texel = texture(u_atlas, v_uv).rgb;

    // Diffuse: how much the face turns toward the sun. The face normal points
    // outward, so we dot it against -u_sun_dir (the direction *toward* the
    // sun). Clamped at 0 — faces turned away from the sun get only ambient.
    float diffuse = max(dot(normalize(v_normal), -u_sun_dir), 0.0);
    vec3 light = vec3(u_ambient) + u_sun_color * diffuse;

    frag_color = vec4(texel * light * v_shade, 1.0);
}
