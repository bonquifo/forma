#version 440
//#include "common.glsl"
//#include "draw.glsl"
layout(location = 0) in vec3 vPosW;
layout(location = 1) in vec3 vNormalW;
layout(location = 0) out vec4 outNormalDepth;
layout(location = 1) out vec4 outMask;
void main() {
    if (dFlag(4.0) && isClipped(vPosW)) discard;
    vec3 pV = (view * vec4(vPosW, 1.0)).xyz;
    vec3 nV = normalize((view * vec4(normalize(vNormalW), 0.0)).xyz);
    if (nV.z < 0.0) nV = -nV;
    outNormalDepth = vec4(nV, -pV.z);
    outMask = vec4(dFlag(2.0) ? 1.0 : 0.0, 0.0, 0.0, 1.0);
}
