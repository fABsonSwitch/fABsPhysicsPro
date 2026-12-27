// A 512 by 16 pixel two-bank receipt strip, with one column per impulse.
uniform sampler2D fppRippleEvents;
uniform int frameCounter;
vec3 fppReceipt(vec3 source) {
    vec2 p = floor(gl_FragCoord.xy);
    if (p.x >= 512.0 || p.y >= 16.0) return source;
    float slot = p.x + 512.0 * floor(p.y / 8.0);
    vec4 event = texture2D(fppRippleEvents, vec2((slot + 0.5) / 1024.0, 0.75));
    float age = float(frameCounter) + 1.0 - event.w;
    if (!(event.z >= 128.0 && event.z <= 255.0 && age >= 0.0 && age < 30.0))
        return vec3(0.03, 0.02, 0.08);
    if (event.y < 0.5) return vec3(1.0, 0.25, 0.05);
    if (event.y < 1.5) return vec3(0.15, 0.55, 1.0);
    return vec3(0.1, 1.0, 0.5);
}
