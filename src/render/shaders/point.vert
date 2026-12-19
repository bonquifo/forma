#version 440
//#include "common.glsl"
layout(location = 0) in vec2 corner;
layout(location = 1) in vec4 posSize;
layout(location = 2) in vec4 color;
layout(location = 0) out vec2 vUV;
layout(location = 1) flat out vec4 vColor;
void main() {
    vec4 clip = proj * view * vec4(posSize.xyz, 1.0);
    // sprite size follows the image height so small renders (thumbnails) keep the same look;
    // alpha scales with pixel count so a fixed number of samples does not saturate small images
    float s = viewport.y / 1100.0;
    float px = posSize.w * max(s, 0.6);
    float densityScale = clamp((viewport.x * viewport.y) / (1700.0 * 1100.0), 0.12, 1.0);
    clip.xy += corner * px * viewport.zw * 2.0 * clip.w;
    clip.xy += jitter.xy * clip.w;
    gl_Position = clip;
    vUV = corner;
    vColor = vec4(srgbToLinear(color.rgb), color.a * densityScale);
}
