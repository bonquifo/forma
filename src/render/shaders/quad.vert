#version 440
//#include "common.glsl"
layout(location = 0) out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    // texture coordinates that address the same screen position on every backend
    float v = p.y * 0.5 + 0.5;
    if (flags2.x > 0.5 && flags2.y < 0.5) v = 1.0 - v;
    vUV = vec2(p.x * 0.5 + 0.5, v);
    gl_Position = vec4(p, 0.0, 1.0);
}
