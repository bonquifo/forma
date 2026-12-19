#version 440
//#include "common.glsl"
layout(location = 0) in vec2 corner;
layout(location = 1) in vec4 centerRadius;
layout(location = 2) in vec4 color;
layout(location = 3) in uint instFlags;
layout(location = 4) in uint instPick;

layout(location = 0) out vec3 vCenterV;     // sphere centre, view space
layout(location = 1) out vec3 vQuadV;       // quad point, view space
layout(location = 2) flat out vec4 vColor;  // linear rgb, alpha
layout(location = 3) flat out uint vFlags;
layout(location = 4) flat out float vRadius;
layout(location = 5) flat out vec3 vCenterW;
layout(location = 6) flat out float vHighlight;

void main() {
    vec3 c = centerRadius.xyz;
    float r = centerRadius.w;
    vFlags = instFlags;
    if (float(instPick) == hover.x) vFlags |= 2u;
    vRadius = r;
    vCenterW = c;
    if ((instFlags & 32u) == 0u && isClipped(c)) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }
    vec3 cv = (view * vec4(c, 1.0)).xyz;
    float s = r;
    if (camPos.w < 0.5) {
        float d2 = dot(cv, cv);
        s = r * sqrt(d2 / max(d2 - r * r, 1e-6)) * 1.45;  // cover the perspective silhouette off-axis
    } else {
        s = r * 1.04;
    }
    vec3 qv = cv + vec3(corner * s, 0.0);
    if (camPos.w < 0.5) qv.z = cv.z + r;  // quad in front of the sphere so it is never near-clipped first
    vCenterV = cv;
    vQuadV = qv;
    vec3 col = srgbToLinear(color.rgb);
    float hl = 0.0;
    if (flags.y > 0.5 && (instFlags & 4u) != 0u && abs(dot(hlPlane.xyz, c) - hlPlane.w) <= hlColor.w) {
        col = hlColor.rgb;
        hl = 1.0;
    }
    vHighlight = hl;
    vColor = vec4(col, color.a);
    vec4 clip = proj * vec4(qv, 1.0);
    clip.xy += jitter.xy * clip.w;
    gl_Position = clip;
}
