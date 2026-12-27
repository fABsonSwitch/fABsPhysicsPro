// Only the private Overworld textured pair accepts the reserved v2 marker.
// Normalized 1/2048 UV increments survive the native half-precision stream.
varying vec2 fppDebrisCorner;
#ifdef FPP_DEBRIS_VERTEX
vec4 fppDebrisColor;
void fppDecodeDebris(inout vec2 uv) {
    fppDebrisCorner = vec2(0.0);
    fppDebrisColor = gl_Color;
    vec4 code = floor(gl_Color * 255.0 + 0.5);
    if (code.r != 247.0 || code.g < 32.0 || code.g >= 48.0 || code.a < 128.0) return;
    vec2 raw = uv * 2048.0;
    vec2 cell = floor(raw + 0.5);
    if (any(lessThan(cell,vec2(0.0))) || any(greaterThan(cell,vec2(2047.0))) ||
        any(greaterThan(abs(raw-cell),vec2(0.16)))) return;
    float bits = (code.g - 32.0)*256.0 + code.b;
    vec2 shift = vec2(floor(bits / 64.0),mod(bits,64.0)) - 31.0;
    if (any(greaterThan(shift,vec2(31.0)))) return;
    fppDebrisCorner = step(vec2(1024.0),cell);
    uv = (mod(cell,1024.0) + 0.5 + fppDebrisCorner.yx * shift) / 1024.0;
    fppDebrisColor = vec4(vec3(mod(code.a,16.0)/15.0),(floor(code.a/16.0)-8.0)/7.0);
}
#else
void fppClipDebris() {
    if (fppDebrisCorner.x + fppDebrisCorner.y > 1.000001) discard;
}
#endif
