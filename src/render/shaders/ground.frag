#version 440
//#include "common.glsl"
layout(location = 0) in vec3 vPosW;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D shadowMap;

float gridLine(vec2 w, float spacing, float px) {
    vec2 g = abs(fract(w / spacing - 0.5) - 0.5) * spacing;
    vec2 fw = fwidth(w) * px;
    vec2 l = 1.0 - smoothstep(vec2(0.0), fw, g);
    return max(l.x, l.y);
}

void main() {
    if (flags2.z > 0.5) discard;
    vec3 V = camPos.w > 0.5 ? -camFwd.xyz : normalize(camPos.xyz - vPosW);
    float sh = sampleShadow(shadowMap, vPosW, vec3(0.0, 0.0, 1.0), vec2(ign(gl_FragCoord.xy, params.x), 0.0));
    float dist = length(vPosW.xy);
    float fade = 1.0 - smoothstep(ground.w * 1.3, ground.w * 4.2, dist);
    float grazing = smoothstep(0.02, 0.25, abs(V.z));
    if (flags.w > 0.5) {
        // silver studio: invisible shadow catcher
        float a = (1.0 - sh) * 0.42 * fade;
        fragColor = vec4(vec3(0.0), a);
        return;
    }
    vec3 base = bgBottom.rgb * 1.05;
    vec3 col = base;
    if (ground.y > 0.5) {
        vec2 w = vPosW.xy + originW.xy;
        float minor = gridLine(w, originW.w, 1.0) * 0.55;
        float major = gridLine(w, originW.w * 5.0, 1.2);
        float g = max(minor * 0.5, major) * grazing;
        col = mix(col, vec3(0.105, 0.115, 0.135), g * 0.85);
    }
    col *= mix(0.42, 1.0, sh);
    float a = fade * (0.75 + 0.25 * grazing);
    fragColor = vec4(col * a, a);
}
