#version 440
//#include "common.glsl"
layout(location = 0) in vec4 vColor;
layout(location = 1) in float vSide;
layout(location = 2) in float vAlong;
layout(location = 3) flat in float vHalfWidth;
layout(location = 4) flat in vec2 vDash;
layout(location = 0) out vec4 fragColor;
void main() {
    float cov = clamp(vHalfWidth + 0.5 - abs(vSide), 0.0, 1.0);
    if (vDash.x > 0.0) {
        float period = vDash.x + vDash.y;
        float m = mod(vAlong, period);
        cov *= clamp(vDash.x - m + 0.5, 0.0, 1.0) * clamp(m + 0.5, 0.0, 1.0);
    }
    float a = vColor.a * cov;
    if (a <= 0.002) discard;
    fragColor = vec4(vColor.rgb * a, a);
}
