#version 400 compatibility
/* RENDERTARGETS: 22 */
/*
const int colortex22Format = RGBA32F;
const bool colortex22Clear = false;
*/
uniform sampler2D colortex22;
uniform float rainStrength;
uniform float thunderStrength;
uniform float frameTime;
uniform int worldTime;
layout(location = 0) out vec4 fppState;

void main() {
    vec4 previous = texelFetch(colortex22, ivec2(0), 0);
    vec4 tick = texelFetch(colortex22, ivec2(1, 0), 0);
    int now = (worldTime % 24000 + 24000) % 24000;
    // Arke multiplies the thunder uniform by the rain strength.
    float thunder = rainStrength > 0.0001 ? clamp(thunderStrength / rainStrength, 0.0, 1.0) : 0.0;
    float weather = 0.75 * rainStrength + 0.25 * thunder;
    vec2 target = vec2(0.9, 0.7) + vec2(0.2, 0.4) * weather;
    if (previous.w != 127.0 || tick.w != 321.0 || !(previous.x >= 0.0)) {
        previous = vec4(float(now)*0.045, target, 127.0);
        tick = vec4(float(now), 0.0, 0.0, 321.0);
    }
    int steps = (now - int(tick.x) + 24000) % 24000;
    if (steps > 20) steps = 1;
    for (int n=0; n<steps; ++n) {
        previous.yz += (target - previous.yz) * (1.0 - exp(-0.2));
        // Compensate for rounding on long-running float clocks.
        float change = previous.y * 0.05 - tick.y;
        precise float advanced = previous.x + change;
        tick.y = (advanced - previous.x) - change;
        previous.x = advanced;
    }
    tick.x = float(now);
    tick.z = steps > 0 ? 0.0 : min(0.05, tick.z + max(frameTime, 0.0));
    fppState = gl_FragCoord.x < 1.0 ? previous : tick;
}
