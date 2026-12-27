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
layout(location = 0) out vec4 fppState;

void main() {
    vec4 previous = texelFetch(colortex22, ivec2(0), 0);
    if (previous.w != 127.0 || !(previous.x >= 0.0)) {
        previous = vec4(0.0, 1.0, 1.0, 127.0);
    }
    float dt = max(frameTime, 0.0);
    float weather = 0.75 * rainStrength + 0.25 * thunderStrength;
    vec2 target = vec2(0.9, 0.7) + vec2(0.2, 0.4) * weather;
    vec2 factors = mix(previous.yz, target, 1.0 - exp(-4.0 * min(dt, 0.25)));
    fppState = vec4(previous.x + dt * factors.x, factors, 127.0);
}
