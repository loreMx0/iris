#version 300 es
precision mediump float;
in vec2 v_texcoord;
uniform sampler2D tex;
out vec4 fragColor;

void main() {
    vec4 pixColor = texture(tex, v_texcoord);
    // Perceptual gamma lift (~1.25x) + gentle 6% gain for dim 220-nit panels
    // Preserves true black (0.0) and avoids harsh clipping on highlights
    vec3 lifted = pow(max(pixColor.rgb, vec3(0.0)), vec3(0.78));
    lifted = clamp(lifted * 1.06, 0.0, 1.0);
    fragColor = vec4(lifted, pixColor.a);
}
