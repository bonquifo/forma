#version 440
//#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 fragColor;
layout(binding = 2) uniform sampler2D aoRaw;
layout(binding = 3) uniform sampler2D normalDepth;
void main() {
    float d0 = textureLod(normalDepth, vUV, 0.0).w;
    if (d0 <= 0.0) { fragColor = vec4(1.0); return; }
    float sum = 0.0, wsum = 0.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            vec2 uv = vUV + vec2(x, y) * viewport.zw;
            float d = textureLod(normalDepth, uv, 0.0).w;
            float w = exp(-abs(d - d0) / max(d0 * 0.02, 1e-3));
            sum += textureLod(aoRaw, uv, 0.0).r * w;
            wsum += w;
        }
    fragColor = vec4(sum / max(wsum, 1e-4));
}
