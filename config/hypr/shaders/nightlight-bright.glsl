#version 300 es
precision mediump float;
in vec2 v_texcoord;
uniform sampler2D tex;
out vec4 fragColor;

void main() {
    vec4 pixColor = texture(tex, v_texcoord);
    // Brightness gamma-lift + warm ~3800K night-light filter
    vec3 lifted = pow(max(pixColor.rgb, vec3(0.0)), vec3(0.78));
    lifted = clamp(lifted * 1.06, 0.0, 1.0);
    vec3 warm = lifted * vec3(1.0, 0.86, 0.66);
    fragColor = vec4(warm, pixColor.a);
}
