// Fragment-only Classic foam. The caller owns a repeat-filtered RG volume.
// localXZ and advectedXZ share a wave anchor and are both in block units.
// controls = (amount, opacity). Use the upward world normal before face reversal.
vec4 fppTile(sampler3D volume, vec3 uvw) {
#ifdef FPP_PADDED_FOAM
    // Repeat manually. The exported border makes trilinear samples at 0 and
    // 1 interpolate between the last and first texel, including between frames.
    const vec3 size = vec3(256.0, 256.0, 16.0);
    uvw = (fract(uvw) * size + 1.0) / (size + 2.0);
#endif
    return textureLod(volume, uvw, 0.0);
}

float fppClassicFoam(sampler3D volume, vec2 localXZ, vec2 advectedXZ, float weight,
                     float pixelHeight, float normalY, float globalSeconds,
                     vec2 controls, float distanceBlend) {
    vec2 uv = mix(localXZ, advectedXZ, clamp(weight * 2.0, 0.2, 1.0));
    float timeSlice = globalSeconds / 360.0;
    vec2 fine = fppTile(volume, vec3(uv * 0.26, timeSlice)).rg;
    vec2 broad = fppTile(volume, vec3(uv * 0.02, timeSlice + 0.5)).rg;
    float medium = fppTile(volume, vec3(uv * 0.10, timeSlice + 1.0)).r;
    float vertical = max(normalY, 0.0);
    vertical *= vertical;
    float crest = clamp(1.2 * pixelHeight * vertical * vertical, 0.0, 1.0);
    float coverage = controls.x * mix(2.8 * fine.r * medium * broad.r, 1.0, crest);
    float opacity = controls.y * (0.4 + 1.6 * fine.g * (1.0 - broad.g));
    return clamp(opacity * smoothstep(0.45, 1.0, coverage), 0.0, 1.0) * distanceBlend;
}

// Use only on the actual water draw after completing both color outputs.
void fppApplyClassicFoam(inout vec4 primary, inout vec4 secondary, vec3 light, float coverage) {
    vec4 tint = vec4(light, 1.0);
    primary = mix(primary, tint, coverage);
    secondary = mix(secondary, tint, coverage);
}
