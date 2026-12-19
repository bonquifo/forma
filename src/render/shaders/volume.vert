#version 440
//#include "common.glsl"
//#include "draw.glsl"
layout(location = 0) in vec3 position;   // unit cube [-1, 1]^3
layout(location = 0) out vec3 vPosW;
void main() {
    vec3 p = position * dVolA.z * 1.002 + dXform.xyz;
    vPosW = p;
    vec4 clip = proj * view * vec4(p, 1.0);
    clip.xy += jitter.xy * clip.w;
    gl_Position = clip;
}
