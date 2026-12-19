#version 440
//#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 fragColor;
layout(binding = 3) uniform sampler2D normalDepth;

vec3 viewPos(vec2 uv, float lin) {
    vec2 ndc = uv * 2.0 - 1.0;
    if (flags2.x > 0.5 && flags2.y < 0.5) ndc.y = -ndc.y;
    vec4 r = invProj * vec4(ndc, 0.5, 1.0);
    r.xyz /= r.w;
    if (camPos.w > 0.5) return vec3(r.xy, -lin);
    return r.xyz / -r.z * lin;
}

void main() {
    vec4 nd = textureLod(normalDepth, vUV, 0.0);
    if (nd.w <= 0.0) { fragColor = vec4(1.0); return; }
    vec3 P = viewPos(vUV, nd.w);
    vec3 N = normalize(nd.xyz);
    float radius = max(0.6, ground.w * 0.045);
    float frame = params.x;
    float occ = 0.0;
    const int kMax = 32;
    int S = int(clamp(hover.z, 4.0, float(kMax)));   // sample count from the GPU quality tier
    vec3 T = normalize(abs(N.z) < 0.9 ? cross(N, vec3(0.0, 0.0, 1.0)) : cross(N, vec3(1.0, 0.0, 0.0)));
    vec3 B = cross(N, T);
    float rnd = ign(gl_FragCoord.xy, frame) * 6.2831853;
    for (int i = 0; i < kMax; ++i) {
        if (i >= S) break;
        float fi = (float(i) + 0.5) / float(S);
        float phi = fi * 37.69911 + rnd;     // golden-angle spiral
        float ct = sqrt(1.0 - fi);
        float st = sqrt(fi);
        vec3 dir = T * (cos(phi) * st) + B * (sin(phi) * st) + N * ct;
        float scale = mix(0.15, 1.0, fract(fi * 7.31 + rnd * 0.159));
        vec3 S3 = P + dir * radius * scale;
        vec4 c = proj * vec4(S3, 1.0);
        vec2 suv = c.xy / c.w * 0.5 + 0.5;
        if (flags2.x > 0.5 && flags2.y < 0.5) suv.y = 1.0 - suv.y;
        float sd = textureLod(normalDepth, suv, 0.0).w;
        if (sd <= 0.0) continue;
        float sceneZ = -sd;
        float range = smoothstep(0.0, 1.0, radius / max(abs(P.z - sceneZ), 1e-4));
        occ += (sceneZ >= S3.z + 0.02 ? 1.0 : 0.0) * range;
    }
    float ao = 1.0 - occ / float(S);
    fragColor = vec4(pow(clamp(ao, 0.0, 1.0), 1.6));
}
