layout(std140, binding = 5) uniform Draw {
    vec4 dColor;      // rgb linear, a opacity
    vec4 dMaterial;   // x roughness, y metallic, z emissive, w flags (1 rim, 2 selected, 4 clip, 8 transparent)
    vec4 dXform;      // xyz translate (relative), w scale
    vec4 dVolA;       // x iso (normalised), y opacity, z half-width (Å), w mode (0 volume, 1 slice)
    vec4 dVolPos;     // rgb positive phase (linear)
    vec4 dVolNeg;     // rgb negative phase (linear)
    vec4 dSlice;      // xyz normal, w d (relative)
    vec4 dVolB;       // x maxAbs, y steps, z center offset unused, w density gain
};
bool dFlag(float bit) { return mod(floor(dMaterial.w / bit), 2.0) > 0.5; }
