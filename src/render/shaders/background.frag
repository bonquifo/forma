#version 440
//#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 fragColor;
void main() {
    if (flags2.z > 0.5) { fragColor = vec4(0.0); return; }
    vec2 px = gl_FragCoord.xy * viewport.zw;
    float yTop = (flags2.x > 0.5 && flags2.y > 0.5) ? px.y : 1.0 - px.y;   // 1 at the top of the image
    vec3 c = mix(bgBottom.rgb, bgTop.rgb, smoothstep(0.0, 1.0, yTop));
    vec2 q = px - vec2(0.5, 0.42);
    q.x *= viewport.x * viewport.w;
    float r = length(q);
    if (flags.w > 1.5) c += vec3(0.010, 0.014, 0.034) * exp(-r * r * 3.0);           // midnight: faint central glow
    else if (flags.w > 0.5) c += vec3(0.06) * exp(-r * r * 2.2);                        // silver studio: soft key spill
    else c += vec3(0.020, 0.022, 0.026) * exp(-r * r * 2.6);
    c *= 1.0 - 0.22 * smoothstep(0.45, 1.15, r);                                        // vignette
    c += (hash12(gl_FragCoord.xy) - 0.5) / 512.0;
    fragColor = vec4(c, 1.0);
}
