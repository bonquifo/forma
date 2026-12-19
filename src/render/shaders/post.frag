#version 440
//#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D hdr;
layout(binding = 2) uniform sampler2D mask;

vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
vec3 linearToSrgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }

void main() {
    vec4 h = textureLod(hdr, vUV, 0.0);
    vec3 c = h.rgb * params.z;
    // selection / hover outline from the mask (outer edge only)
    vec4 m0 = textureLod(mask, vUV, 0.0);
    float sel = 0.0, hov = 0.0;
    float r = max(1.0, viewport.y / 1000.0) * 1.6;
    for (int i = 0; i < 8; ++i) {
        float a = float(i) * 0.785398;
        vec4 m = textureLod(mask, vUV + vec2(cos(a), sin(a)) * r * viewport.zw, 0.0);
        sel = max(sel, m.r);
        hov = max(hov, m.g);
    }
    float outlineSel = step(0.5, sel) * (1.0 - step(0.5, m0.r));
    float outlineHov = step(0.5, hov) * (1.0 - step(0.5, m0.g)) * (1.0 - outlineSel);
    vec3 mapped = aces(c);
    mapped = mix(mapped, aces(selColor.rgb * 1.6), outlineSel * 0.95);
    mapped = mix(mapped, vec3(0.92), outlineHov * 0.55);
    vec3 outc = linearToSrgb(mapped);
    outc += (hash12(gl_FragCoord.xy + params.x) - 0.5) / 255.0;
    float alpha = flags2.z > 0.5 ? clamp(h.a + outlineSel, 0.0, 1.0) : 1.0;
    if (flags2.z > 0.5) outc *= alpha;   // premultiplied for transparent export
    fragColor = vec4(outc, alpha);
}
