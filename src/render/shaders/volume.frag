#version 440
#extension GL_EXT_control_flow_attributes : require
//#include "common.glsl"
//#include "draw.glsl"
layout(location = 0) in vec3 vPosW;
layout(location = 0) out vec4 fragColor;
layout(binding = 3) uniform sampler2D normalDepth;
layout(binding = 4) uniform sampler3D volTex;

float psiAt(vec3 p, vec3 c, float h) { return textureLod(volTex, (p - c) / (2.0 * h) + 0.5, 0.0).r; }
void composite(inout vec4 acc, vec3 col, float a) { acc.rgb += (1.0 - acc.a) * col * a; acc.a += (1.0 - acc.a) * a; }

void main() {
    vec3 c = dXform.xyz;
    float h = dVolA.z;
    vec3 ro, rd;
    if (camPos.w > 0.5) { rd = camFwd.xyz; ro = vPosW - rd * (8.0 * h); }
    else { ro = camPos.xyz; rd = normalize(vPosW - camPos.xyz); }
    vec3 inv = 1.0 / rd;
    vec3 t0 = (c - vec3(h) - ro) * inv, t1 = (c + vec3(h) - ro) * inv;
    vec3 tmin = min(t0, t1), tmax = max(t0, t1);
    float tn = max(max(tmin.x, tmin.y), max(tmin.z, 0.0));
    float tf = min(min(tmax.x, tmax.y), tmax.z);
    if (tn >= tf) discard;
    vec2 suv = gl_FragCoord.xy * viewport.zw;
    float lin = textureLod(normalDepth, suv, 0.0).w;
    if (lin > 0.0) {
        float tl = (lin - dot(ro - camPos.xyz, camFwd.xyz)) / max(dot(rd, camFwd.xyz), 1e-4);
        tf = min(tf, tl);
        if (tn >= tf) discard;
    }
    float iso = dVolA.x;
    if (dVolA.w > 0.5) {
        // density slice: signed ψ on a plane, diverging phase colours
        float den = dot(dSlice.xyz, rd);
        if (abs(den) < 1e-5) discard;
        float ts = (dSlice.w - dot(dSlice.xyz, ro)) / den;
        if (ts < tn || ts > tf) discard;
        float psi = psiAt(ro + rd * ts, c, h);
        float a = abs(psi);
        vec3 phase = psi >= 0.0 ? dVolPos.rgb : dVolNeg.rgb;
        float v = pow(a, 0.5);
        float contour = 1.0 - smoothstep(0.0, 0.015, abs(fract(log2(max(a, 1e-6) / max(iso, 1e-6)) * 1.0) - 0.0));
        vec3 col = phase * v * 1.4 + vec3(0.6) * contour * step(iso, a) * 0.15;
        float alpha = clamp(dVolA.y * (0.15 + 0.85 * v), 0.0, 1.0);
        fragColor = vec4(col * alpha, alpha);
        return;
    }
    int steps = int(dVolB.y);
    float dt = (tf - tn) / float(steps);
    float t = tn + dt * ign(gl_FragCoord.xy, params.x);
    vec4 acc = vec4(0.0);
    float prevA = abs(psiAt(ro + rd * t, c, h));
    float sigma = dVolB.w * dVolA.y;
    vec3 L = iso * vec3(1.0, 2.4, 5.2);   // nested isosurface shells at |ψ| = iso × {1, 2.4, 5.2}
    vec3 shellOn = vec3(lessThan(L, vec3(1.0)));
    // [[...]] attributes keep these as real loops and branches in every backend's shader code (HLSL
    // compilers otherwise may flatten the branch and fetch the gradient on every step)
    [[dont_unroll]] for (int i = 0; i < 512; ++i) {
        if (i >= steps || acc.a > 0.985) break;
        t += dt;
        vec3 p = ro + rd * t;
        float psi = psiAt(p, c, h);
        float a = abs(psi);
        float rho = a * a;
        vec3 phase = psi >= 0.0 ? dVolPos.rgb : dVolNeg.rgb;
        vec3 crossed = shellOn * vec3(lessThan((vec3(a) - L) * (vec3(prevA) - L), vec3(0.0)));
        [[dont_flatten]] if (crossed.x + crossed.y + crossed.z > 0.0) {
            // one gradient serves every shell crossed in this step (same sample point)
            float e = 0.5 * h / 160.0;
            vec3 g = vec3(abs(psiAt(p + vec3(e, 0, 0), c, h)) - abs(psiAt(p - vec3(e, 0, 0), c, h)),
                          abs(psiAt(p + vec3(0, e, 0), c, h)) - abs(psiAt(p - vec3(0, e, 0), c, h)),
                          abs(psiAt(p + vec3(0, 0, e), c, h)) - abs(psiAt(p - vec3(0, 0, e), c, h)));
            vec3 n = length(g) > 0.0 ? -normalize(g) : -rd;
            float facing = abs(dot(n, rd));
            float lit = 0.45 + 0.55 * max(dot(n, lightDir.xyz), 0.0);
            vec3 sa = clamp(vec3(0.16, 0.10, 0.10) * dVolA.y * mix(2.6, 0.6, facing), 0.0, 0.6) * crossed;
            vec3 col = phase * lit * 1.6;
            composite(acc, col, sa.x);   // front to back in level order, as the shells nest
            composite(acc, col, sa.y);
            composite(acc, col, sa.z);
        }
        float inside = smoothstep(iso * 0.55, iso * 1.25, a);
        float dens = rho * sigma * (0.12 + 0.88 * inside);
        float alpha = 1.0 - exp(-dens * dt);
        vec3 emit = phase * (0.35 + 2.4 * sqrt(rho));
        acc.rgb += (1.0 - acc.a) * emit * alpha;
        acc.a += (1.0 - acc.a) * alpha;
        prevA = a;
    }
    fragColor = acc;
}
