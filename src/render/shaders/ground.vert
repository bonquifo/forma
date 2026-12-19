#version 440
//#include "common.glsl"
layout(location = 0) in vec2 corner;
layout(location = 0) out vec3 vPosW;
void main() {
    float s = ground.w * 7.0;
    vec3 p = vec3(corner * s, ground.x);
    vPosW = p;
    vec4 clip = proj * view * vec4(p, 1.0);
    clip.xy += jitter.xy * clip.w;
    gl_Position = clip;
}
