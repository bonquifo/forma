#version 440
//#include "common.glsl"
layout(location = 0) in vec3 vPosW;
layout(location = 1) in vec3 vNormalW;
layout(location = 2) in float vT;
layout(location = 3) flat in vec4 vColorA;
layout(location = 4) flat in vec4 vColorB;
layout(location = 5) flat in uint vFlags;
layout(location = 6) flat in float vHighlight;
layout(location = 0) out vec4 outNormalDepth;
layout(location = 1) out vec4 outMask;

void main() {
    vec3 nV = normalize((view * vec4(normalize(vNormalW), 0.0)).xyz);
    vec3 pV = (view * vec4(vPosW, 1.0)).xyz;
    outNormalDepth = vec4(nV, -pV.z);
    outMask = vec4((vFlags & 1u) != 0u ? 1.0 : 0.0, (vFlags & 2u) != 0u ? 1.0 : 0.0, (vFlags & 16u) != 0u ? 1.0 : 0.0, 1.0);
}
