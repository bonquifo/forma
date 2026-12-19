#version 440
//#include "common.glsl"
// Shadow-map pass for tubes. The inputs mirror tube.vert's outputs exactly so the
// vertex and pixel stages share one register layout; Direct3D 11 rejects a draw
// whose pixel-shader input signature does not line up with the vertex outputs.
layout(location = 0) in vec3 vPosW;
layout(location = 1) in vec3 vNormalW;
layout(location = 2) in float vT;
layout(location = 3) flat in vec4 vColorA;
layout(location = 4) flat in vec4 vColorB;
layout(location = 5) flat in uint vFlags;
layout(location = 6) flat in float vHighlight;
layout(location = 0) out vec4 outDepth;
void main() { outDepth = vec4(gl_FragCoord.z); }
