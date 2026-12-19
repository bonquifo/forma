#version 440
//#include "common.glsl"
layout(location = 0) in vec2 corner;        // x: 0 at a, 1 at b; y: -1 / +1 side
layout(location = 1) in vec4 aWidth;
layout(location = 2) in vec4 bDash;
layout(location = 3) in vec4 color;
layout(location = 4) in float gap;
layout(location = 0) out vec4 vColor;
layout(location = 1) out float vSide;       // signed pixel distance from the centre line
layout(location = 2) out float vAlong;      // pixels from a
layout(location = 3) flat out float vHalfWidth;
layout(location = 4) flat out vec2 vDash;   // dash, gap (px)

vec4 clipToNear(vec4 p, vec4 q) {
    // clip segment endpoint p against the near plane (w > eps) towards q
    float eps = 1e-4;
    if (p.w >= eps) return p;
    float t = (eps - p.w) / (q.w - p.w);
    return mix(p, q, t);
}

void main() {
    mat4 vp = proj * view;
    vec4 ca = vp * vec4(aWidth.xyz, 1.0);
    vec4 cb = vp * vec4(bDash.xyz, 1.0);
    if (ca.w < 1e-4 && cb.w < 1e-4) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }
    vec4 pa = clipToNear(ca, cb), pb = clipToNear(cb, ca);
    vec2 half_ = viewport.xy * 0.5;
    vec2 sa = pa.xy / pa.w * half_, sb = pb.xy / pb.w * half_;
    vec2 d = sb - sa;
    float len = length(d);
    vec2 dir = len > 1e-5 ? d / len : vec2(1.0, 0.0);
    vec2 nrm = vec2(-dir.y, dir.x);
    // widths and dash patterns are authored for a ~1000 px tall image; taller targets (high-DPI
    // viewports, 4K/8K exports) scale them like labels and the path tracer's overlay pass do
    float ls = max(1.0, viewport.y / 1000.0);
    float width = aWidth.w * ls;
    float hw = width * 0.5 + 1.0;
    vec4 p = mix(pa, pb, corner.x);
    vec2 sp = mix(sa, sb, corner.x) + dir * (corner.x * 2.0 - 1.0) * 1.0 + nrm * corner.y * hw;
    p.xy = sp / half_ * p.w;
    p.z -= 2e-4 * p.w;      // pull towards the camera so lines on surfaces win the depth test
    p.xy += jitter.xy * p.w;
    gl_Position = p;
    vColor = vec4(srgbToLinear(color.rgb), color.a);
    vSide = corner.y * hw;
    vAlong = corner.x * len;
    vHalfWidth = width * 0.5;
    vDash = vec2(bDash.w, gap) * ls;
}
