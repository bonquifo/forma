#version 440
//#include "common.glsl"
layout(location = 0) in vec3 ring;          // cos, sin, t (0 at a, 1 at b)
layout(location = 1) in vec4 aRadius;
layout(location = 2) in vec3 bPos;
layout(location = 3) in uint instFlags;
layout(location = 4) in vec4 colorA;
layout(location = 5) in vec4 colorB;
layout(location = 6) in uint instPick;

layout(location = 0) out vec3 vPosW;
layout(location = 1) out vec3 vNormalW;
layout(location = 2) out float vT;
layout(location = 3) flat out vec4 vColorA;
layout(location = 4) flat out vec4 vColorB;
layout(location = 5) flat out uint vFlags;
layout(location = 6) flat out float vHighlight;

void main() {
    vec3 a = aRadius.xyz, b = bPos;
    float r = aRadius.w;
    vFlags = instFlags;
    if (float(instPick) == hover.y) vFlags |= 2u;
    if ((instFlags & 32u) == 0u && (isClipped(a) || isClipped(b))) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }
    vec3 axis = b - a;
    float len = length(axis);
    vec3 w = len > 1e-6 ? axis / len : vec3(0.0, 0.0, 1.0);
    vec3 u = normalize(abs(w.z) < 0.9 ? cross(w, vec3(0.0, 0.0, 1.0)) : cross(w, vec3(1.0, 0.0, 0.0)));
    vec3 v = cross(w, u);
    vec3 n = u * ring.x + v * ring.y;
    vec3 p = a + axis * ring.z + n * r;
    vPosW = p;
    vNormalW = n;
    vT = ring.z;
    vec3 ca = srgbToLinear(colorA.rgb), cb = srgbToLinear(colorB.rgb);
    float hl = 0.0;
    if (flags.y > 0.5 && (instFlags & 4u) != 0u) {
        bool ha = abs(dot(hlPlane.xyz, a) - hlPlane.w) <= hlColor.w;
        bool hb = abs(dot(hlPlane.xyz, b) - hlPlane.w) <= hlColor.w;
        if (ha && hb) { ca = hlColor.rgb; cb = hlColor.rgb; hl = 1.0; }
    }
    vHighlight = hl;
    vColorA = vec4(ca, colorA.a);
    vColorB = vec4(cb, colorB.a);
    vec4 clip = proj * view * vec4(p, 1.0);
    clip.xy += jitter.xy * clip.w;
    gl_Position = clip;
}
