// Generated only for the 3LR overworld textured pair. Ordinary UVs, including
// liquid and ripple markers, never enter the two reserved positive bands.
varying vec2 fppDebrisCorner;
#ifdef FPP_DEBRIS_VERTEX
void fppDecodeDebris(inout vec2 uv) {
    fppDebrisCorner = vec2(0.0);
    bool x = uv.x >= 256.0 && uv.x < 512.0;
    bool y = uv.y >= 512.0 && uv.y < 1024.0;
    if (!(x || (uv.x >= 64.0 && uv.x < 128.0)) ||
        !(y || (uv.y >= 128.0 && uv.y < 256.0))) return;
    vec2 start = vec2(x ? 256.0 : 64.0, y ? 512.0 : 128.0);
    vec2 bits = (uv / start - 1.0) * 8388608.0;
    vec2 across = floor(bits * (1.0 / 512.0));
    vec2 crossDelta = (bits - across * 512.0 - 256.0) * (1.0 / 8192.0);
    if (any(lessThanEqual(crossDelta, vec2(-0.03125))) ||
        (!x && crossDelta.x != 0.0) || (!y && crossDelta.y != 0.0)) return;
    uv = across / 16383.0 + crossDelta.yx;
    fppDebrisCorner = vec2(x ? 1.0 : 0.0, y ? 1.0 : 0.0);
}
#else
void fppClipDebris() {
    if (fppDebrisCorner.x + fppDebrisCorner.y > 1.000001) discard;
}
#endif
