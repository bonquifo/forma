#version 440
//#include "common.glsl"
//#include "draw.glsl"
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 vPosW;
layout(location = 1) out vec3 vNormalW;
void main() {
    vec3 p = position * dXform.w + dXform.xyz;
    vPosW = p;
    vNormalW = normal;
    vec4 clip = proj * view * vec4(p, 1.0);
    clip.xy += jitter.xy * clip.w;
    gl_Position = clip;
}
