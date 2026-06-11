#version 410 core
in vec2  v_uv;
in float v_shade;
in vec3  v_normal;

uniform sampler2D u_atlas;

out vec4 frag_color;

void main() {
    vec3 texel = texture(u_atlas, v_uv).rgb;
    // Fixed "from-above-right" light — the held cube lives in view space, so
    // world lighting doesn't apply. This just gives it a pleasant isometric
    // shading.
    vec3 L = normalize(vec3(0.3, 1.0, 0.6));
    float diffuse = max(dot(normalize(v_normal), L), 0.0);
    float light = 0.45 + 0.55 * diffuse;
    frag_color = vec4(texel * v_shade * light, 1.0);
}
