#version 440
//#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D current;
layout(binding = 2) uniform sampler2D history;
void main() {
    vec4 c = texture(current, vUV);
    float n = flags2.w;
    if (n < 0.5) { fragColor = c; return; }
    fragColor = mix(texture(history, vUV), c, 1.0 / (n + 1.0));
}
