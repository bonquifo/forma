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
layout(location = 0) out vec4 outDepth;

void main() {
    vec3 pV, nV;
    if (!sphereHit(vCenterV, vRadius, vQuadV, pV, nV)) discard;
    float d = depthFromClip(proj * vec4(pV, 1.0));
    gl_FragDepth = d;
    outDepth = vec4(d);
}
