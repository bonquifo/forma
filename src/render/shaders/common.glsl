// Shared declarations for FORMA shaders (inlined at build time).
layout(std140, binding = 0) uniform Frame {
    mat4 view;
    mat4 proj;
    mat4 invView;
    mat4 invProj;
    mat4 lightViewProj;
    vec4 viewport;     // w, h, 1/w, 1/h
    vec4 camPos;       // xyz eye (relative to render origin), w = 1 orthographic
    vec4 camFwd;       // xyz forward (world), w = near
    vec4 lightDir;     // xyz unit direction towards the key light (world), w = key intensity
    vec4 clipPlane;    // xyz n, w d (relative coordinates): dot(n,p) > d is clipped
    vec4 hlPlane;      // xyz n, w d
    vec4 hlColor;      // rgb linear, w tolerance (Å)
    vec4 flags;        // x clip on, y highlight on, z depth zero-to-one, w environment preset (0 graphite, 1 silver, 2 midnight)
    vec4 bgTop;        // rgb linear
    vec4 bgBottom;     // rgb linear
    vec4 ground;       // x z (relative), y grid on, z shadows on, w scene radius
    vec4 params;       // x frame index, y ao strength, z exposure, w light softness
    vec4 jitter;       // xy NDC jitter, z light intensity scale, w shadow map texel
    vec4 selColor;     // rgb selection colour (linear), w hover strength
    vec4 originW;      // xyz world position of the render origin, w grid spacing
    vec4 flags2;       // x yUpInNDC, y yUpInFramebuffer, z transparent background, w accumulated frames
    vec4 hover;        // x hovered atom pick index, y hovered bond pick index (-1 = none), z SSAO samples
};

const float PI = 3.14159265358979;

vec3 srgbToLinear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
// interleaved gradient noise, decorrelated per frame
float ign(vec2 px, float frame) {
    px += frame * 5.588238;
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

bool isClipped(vec3 p) { return flags.x > 0.5 && dot(clipPlane.xyz, p) > clipPlane.w; }

float depthFromClip(vec4 clip) {
    float z = clip.z / clip.w;
    return flags.z > 0.5 ? z : z * 0.5 + 0.5;
}

// ---------------------------------------------------------------- studio environment
vec3 envBase(vec3 R) {
    float preset = flags.w;
    vec3 top, hor, bot;
    if (preset < 0.5) { top = vec3(0.080, 0.088, 0.104); hor = vec3(0.034, 0.038, 0.046); bot = vec3(0.012, 0.013, 0.016); }
    else if (preset < 1.5) { top = vec3(0.86, 0.87, 0.89); hor = vec3(0.50, 0.51, 0.54); bot = vec3(0.20, 0.205, 0.215); }
    else { top = vec3(0.020, 0.026, 0.060); hor = vec3(0.010, 0.013, 0.030); bot = vec3(0.003, 0.004, 0.008); }
    float z = clamp(R.z, -1.0, 1.0);
    return z > 0.0 ? mix(hor, top, pow(z, 0.55)) : mix(hor, bot, pow(-z, 0.45));
}

float softbox(vec3 R, vec3 axis, float size, float blur) {
    float c = dot(R, axis);
    float a = acos(clamp(c, -1.0, 1.0));
    return 1.0 - smoothstep(size - blur, size + blur, a);
}

vec3 keyFrameRight() { vec3 r = normalize(cross(vec3(0.0, 0.0, 1.0), lightDir.xyz)); return length(r) > 0.0 ? r : vec3(1, 0, 0); }

/// Procedural studio environment: gradient dome plus softbox panels that follow the key light rig.
vec3 envColor(vec3 R, float rough) {
    vec3 c = envBase(R);
    float blur = mix(0.03, 0.55, rough);
    float lift = flags.w > 1.5 ? 0.55 : (flags.w > 0.5 ? 1.6 : 1.0);
    vec3 L = lightDir.xyz;
    vec3 side = keyFrameRight();
    vec3 fill = normalize(-L * 0.6 + side * 0.9 + vec3(0.0, 0.0, 0.35));
    vec3 topBox = normalize(vec3(0.0, 0.0, 1.0) - L * 0.15);
    float k = softbox(R, L, 0.30, blur) * 2.4 + softbox(R, fill, 0.42, blur) * 0.55 + softbox(R, topBox, 0.55, blur) * 0.65;
    vec3 tint = flags.w > 1.5 ? vec3(0.62, 0.70, 1.0) : vec3(1.0, 0.985, 0.96);
    float energy = mix(1.0, 0.35, rough);  // rough surfaces spread the panel energy
    return c + tint * k * lift * energy * jitter.z;
}

vec3 fresnelSchlick(float cosT, vec3 F0) { return F0 + (1.0 - F0) * pow(1.0 - cosT, 5.0); }

float ggx(float NdH, float a) {
    float a2 = a * a;
    float d = NdH * NdH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

/// Physically-motivated studio shading (world-space vectors).
vec3 shadeSurface(vec3 N, vec3 V, vec3 albedo, float rough, float metal, float shadow, float ao) {
    rough = clamp(rough, 0.04, 1.0);
    vec3 L = lightDir.xyz;
    vec3 H = normalize(L + V);
    float NdL = max(dot(N, L), 0.0), NdV = max(dot(N, V), 1e-4), NdH = max(dot(N, H), 0.0);
    vec3 F0 = mix(vec3(0.04), albedo, metal);
    vec3 F = fresnelSchlick(NdV, F0);
    vec3 kd = (1.0 - F) * (1.0 - metal);
    float key = lightDir.w * jitter.z;
    // direct key light (GGX + Lambert), shadowed
    float a = rough * rough;
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float G = (NdL / (NdL * (1.0 - k) + k)) * (NdV / (NdV * (1.0 - k) + k));
    vec3 spec = ggx(NdH, a) * G * fresnelSchlick(max(dot(H, V), 0.0), F0) / max(4.0 * NdL * NdV, 1e-4);
    vec3 direct = (kd * albedo / PI + spec) * NdL * key * shadow * 3.1;
    // fill and rim (unshadowed, soft)
    vec3 side = keyFrameRight();
    vec3 fillDir = normalize(-L * 0.55 + side * 0.8 + vec3(0.0, 0.0, 0.2));
    vec3 rimDir = normalize(-V * 0.85 + vec3(0.0, 0.0, 0.6));
    float fillI = flags.w > 1.5 ? 0.18 : (flags.w > 0.5 ? 0.45 : 0.32);
    vec3 fill = kd * albedo / PI * max(dot(N, fillDir), 0.0) * fillI * 3.1;
    float rim = pow(1.0 - NdV, 3.0) * max(dot(N, rimDir), 0.0) * (flags.w > 1.5 ? 0.25 : 0.5);
    // image-based ambient from the procedural studio
    vec3 irr = envColor(N, 1.0);
    vec3 R = reflect(-V, N);
    vec3 envSpec = envColor(R, rough);
    float specOcc = clamp(pow(NdV + ao, exp2(-16.0 * rough - 1.0)) - 1.0 + ao, 0.0, 1.0);
    vec3 ambient = kd * albedo * irr * ao * 1.15 + envSpec * F * specOcc;
    return direct + fill + ambient + rim * mix(vec3(1.0), albedo, metal) * ao;
}

float sampleShadow(sampler2D shadowMap, vec3 worldRel, vec3 N, vec2 noise) {
    if (ground.z < 0.5) return 1.0;
    vec3 p = worldRel + N * (0.04 + 0.002 * ground.w);
    vec4 lc = lightViewProj * vec4(p, 1.0);
    vec3 ndc = lc.xyz / lc.w;
    vec2 uv = ndc.xy * 0.5 + 0.5;
    if (flags2.x > 0.5 && flags2.y < 0.5) uv.y = 1.0 - uv.y;  // D3D/Metal: NDC y up, framebuffer origin top-left
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return 1.0;
    float d = flags.z > 0.5 ? ndc.z : ndc.z * 0.5 + 0.5;
    float radius = mix(1.0, 5.0, params.w) * jitter.w;
    float lit = 0.0;
    float ang = noise.x * 6.2831853;
    mat2 rot = mat2(cos(ang), sin(ang), -sin(ang), cos(ang));
    const vec2 disk[12] = vec2[12](vec2(-0.326, -0.406), vec2(-0.840, -0.074), vec2(-0.696, 0.457), vec2(-0.203, 0.621),
                                   vec2(0.962, -0.195), vec2(0.473, -0.480), vec2(0.519, 0.767), vec2(0.185, -0.893),
                                   vec2(0.507, 0.064), vec2(0.896, 0.412), vec2(-0.322, -0.933), vec2(-0.792, -0.598));
    for (int i = 0; i < 12; ++i) {
        float s = texture(shadowMap, uv + rot * disk[i] * radius).r;
        lit += d - 0.0015 <= s ? 1.0 : 0.0;
    }
    return lit / 12.0;
}
