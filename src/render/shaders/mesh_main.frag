#version 440
//#include "common.glsl"
//#include "draw.glsl"
layout(location = 0) in vec3 vPosW;
layout(location = 1) in vec3 vNormalW;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D shadowMap;
layout(binding = 2) uniform sampler2D aoTex;

void main() {
    if (dFlag(4.0) && isClipped(vPosW)) discard;
    vec3 N = normalize(vNormalW);
    vec3 V = camPos.w > 0.5 ? -camFwd.xyz : normalize(camPos.xyz - vPosW);
    if (dot(N, V) < 0.0) N = -N;   // two-sided
    bool transparent = dFlag(8.0);
    vec2 uv = gl_FragCoord.xy * viewport.zw;
    float ao = transparent ? 1.0 : mix(1.0, texture(aoTex, uv).r, params.y);
    float sh = transparent ? 1.0 : sampleShadow(shadowMap, vPosW, N, vec2(ign(gl_FragCoord.xy, params.x), 0.0));
    vec3 albedo = dColor.rgb;
    // selection tint only on opaque surfaces: translucent sheets keep their true colour (outline/handle show selection)
    if (dFlag(2.0) && !transparent) albedo = mix(albedo, selColor.rgb, 0.2);
    vec3 col = shadeSurface(N, V, albedo, dMaterial.x, dMaterial.y, sh, ao);
    col += albedo * dMaterial.z;
    float a = dColor.a;
    if (dFlag(1.0)) {
        float f = pow(1.0 - abs(dot(N, V)), 2.0);
        a = clamp(a * (0.45 + 2.2 * f), 0.0, 1.0);
        col += albedo * f * 0.6;
    }
    if (!transparent) a = 1.0;
    fragColor = vec4(col * a, a);
}
