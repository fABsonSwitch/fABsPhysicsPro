// Inputs are local horizontal block coordinates, simulated seconds and
// the obstruction mask from the mesh. Geometry and shading share the phase.
vec3 fppSpectrum(vec2 point, float seconds, float mask, float height, int bands, out vec2 advected) {
    vec2 p = point * (0.035 * FPP_HORIZONTAL);
    float frequency = 6.0;
    float speed = 2.0;
    float amplitude = 1.0;
    float total = 0.0;
    float elevation = 0.0;
    vec2 gradient = vec2(0.0);
    float drag = 0.048 * clamp(2.0 * mask, 0.1, 1.0);
    for (int i = 0; i < bands; ++i) {
        float angle = 12.0 * float(i);
        vec2 dir = vec2(sin(angle), cos(angle));
        float phase = frequency * dot(p, dir) + speed * (seconds * 0.45);
        float value = exp(sin(phase) - 1.0) * amplitude;
        vec2 force = dir * (value * cos(phase));
        p -= force * drag;
        gradient += force / pow(amplitude, 0.75);
        elevation += value;
        total += amplitude;
        frequency *= 1.18;
        speed *= 1.07;
        amplitude *= 0.8;
    }
    advected = p / (0.035 * FPP_HORIZONTAL);
    vec2 slope = -gradient * (height * max(mask, 0.1) / pow(total, 0.25));
    return vec3(slope.x, (elevation / total - 0.5) * 13.0 * height * max(mask, 0.0), slope.y);
}
vec3 fppSpectrum(vec2 point, float seconds, float mask, float height, int bands) {
    vec2 unused;
    return fppSpectrum(point, seconds, mask, height, bands, unused);
}
