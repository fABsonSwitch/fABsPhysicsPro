// hull: kind, distance or relative height, distance to the hull surface.
bool fppHullHides(vec4 hull, float waterDistance, vec3 ray, float waterHeight) {
    float travel = hull.z - waterDistance;
    // The mask stores half floats, so allow for their rounding far away.
    float slack = max(0.02, hull.z * 0.001);
    if (hull.x > 0.75) return travel >= -slack && travel <= hull.y + slack;
    if (hull.x < 0.25) return false;
    // Rafts and unknown models keep the earlier estimate.
    float gap = waterHeight - hull.y;
    bool above = hull.z < 7.0 && ray.y < -0.4 * length(ray);
    return travel >= -0.02 && travel <= 1.75 && gap >= -0.02 && (above || gap <= 0.5625);
}
