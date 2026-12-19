#version 440
//#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 1) flat in vec4 vColor;
layout(location = 0) out vec4 fragColor;
void main() {
    float r2 = dot(vUV, vUV);
    if (r2 > 1.0) discard;
    float a = vColor.a * exp(-r2 * 3.0);
    fragColor = vec4(vColor.rgb * a, a);
}
