#version 440
//#include "common.glsl"
layout(location = 0) in vec3 vPosW;
layout(location = 1) in vec3 vNormalW;
layout(location = 2) in float vT;
layout(location = 3) flat in vec4 vColorA;
layout(location = 4) flat in vec4 vColorB;
layout(location = 5) flat in uint vFlags;
layout(location = 6) flat in float vHighlight;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D shadowMap;
layout(binding = 2) uniform sampler2D aoTex;

void main() {
    vec3 N = normalize(vNormalW);
    vec3 V = camPos.w > 0.5 ? -camFwd.xyz : normalize(camPos.xyz - vPosW);
    vec4 base = vT < 0.5 ? vColorA : vColorB;
    float rough = float((vFlags >> 16) & 255u) / 255.0;
    float metal = float((vFlags >> 24) & 255u) / 255.0;
    vec2 uv = gl_FragCoord.xy * viewport.zw;
    float ao = mix(1.0, texture(aoTex, uv).r, params.y);
    float sh = sampleShadow(shadowMap, vPosW, N, vec2(ign(gl_FragCoord.xy, params.x), 0.0));
    vec3 albedo = base.rgb;
    if ((vFlags & 1u) != 0u) albedo = mix(albedo, selColor.rgb, 0.22);
    vec3 col = shadeSurface(N, V, albedo, rough, metal, sh, ao);
    if ((vFlags & 16u) != 0u) col += albedo * 0.35;     // emphasised rotatable bond glows softly
    if (vHighlight > 0.5) col += base.rgb * 0.18;
    if ((vFlags & 2u) != 0u) col *= 1.0 + selColor.w;
    bool ghost = (vFlags & 64u) != 0u;
    float a = ghost ? base.a : 1.0;
    fragColor = vec4(col * a, a);
}
