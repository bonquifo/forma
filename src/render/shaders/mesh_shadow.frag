#version 440
//#include "common.glsl"
// Shadow-map pass for meshes. The inputs mirror mesh.vert's outputs exactly so the
// vertex and pixel stages share one register layout (required by Direct3D 11).
layout(location = 0) in vec3 vPosW;
layout(location = 1) in vec3 vNormalW;
layout(location = 0) out vec4 outDepth;
void main() { outDepth = vec4(gl_FragCoord.z); }
