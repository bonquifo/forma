#version 440
//#include "common.glsl"
//#include "sphere_hit.glsl"
layout(location = 0) in vec3 vCenterV;
layout(location = 1) in vec3 vQuadV;
layout(location = 2) flat in vec4 vColor;
layout(location = 3) flat in uint vFlags;
layout(location = 4) flat in float vRadius;
layout(location = 5) flat in vec3 vCenterW;
layout(location = 6) flat in float vHighlight;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D shadowMap;
layout(binding = 2) uniform sampler2D aoTex;

void main() {
    vec3 pV, nV;
    if (!sphereHit(vCenterV, vRadius, vQuadV, pV, nV)) discard;
    vec4 clip = proj * vec4(pV, 1.0);
    gl_FragDepth = depthFromClip(clip);
    vec3 N = normalize((invView * vec4(nV, 0.0)).xyz);
    vec3 pW = (invView * vec4(pV, 1.0)).xyz;
    vec3 V = camPos.w > 0.5 ? -camFwd.xyz : normalize(camPos.xyz - pW);
    float rough = float((vFlags >> 16) & 255u) / 255.0;
    float metal = float((vFlags >> 24) & 255u) / 255.0;
    vec2 uv = gl_FragCoord.xy * viewport.zw;
    float ao = mix(1.0, texture(aoTex, uv).r, params.y);
    float sh = sampleShadow(shadowMap, pW, N, vec2(ign(gl_FragCoord.xy, params.x), 0.0));
    vec3 albedo = vColor.rgb;
    if ((vFlags & 1u) != 0u) albedo = mix(albedo, selColor.rgb, 0.22);
    vec3 col = shadeSurface(N, V, albedo, rough, metal, sh, ao);
    if (vHighlight > 0.5) col += vColor.rgb * 0.22;
    if ((vFlags & 2u) != 0u) col *= 1.0 + selColor.w;
    bool ghost = (vFlags & 64u) != 0u;
    float a = ghost ? vColor.a : 1.0;
    fragColor = vec4(col * a, a);
}
