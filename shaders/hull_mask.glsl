// Distance water can cover in front of a boat's inner surface, in blocks.
// x: 1 inner surface with y = distance, 0 outer surface, 0.5 unknown model.
// Units below are model pixels. The box is the hull's outer footprint, up to
// half a block above the rim. Anything beyond it is water in front of the boat
// or a wave that swamps it. Use 0.0 to hide water below the rim only.
const float FPP_HULL_CREST = 8.0;

vec2 fppHullTravel(vec2 uv, vec3 view, vec3 viewUp, vec3 px, vec3 py, vec2 tx, vec2 ty) {
    float det = tx.x * ty.y - tx.y * ty.x;
    if (abs(det) < 1.0e-16) return vec2(0.5, 0.0);
    vec3 alongU = (px * ty.y - py * tx.y) / det;
    vec3 alongV = (py * tx.x - px * ty.x) / det;
    float wide = length(alongU) * 16.0;
    float rows = length(alongV) * 16.0;
    // Boats use 128 x 64 textures and chest boats 128 x 128.
    bool chest = rows > 96.0;
    float high = chest ? 128.0 : 64.0;
    if (abs(wide - 128.0) > 6.0 || abs(rows - high) > high * 0.05) return vec2(0.5, 0.0);

    vec3 ray = normalize(-view);
    vec3 axisU = normalize(alongU);
    vec3 axisV = normalize(alongV);
    vec3 axisN = normalize(cross(axisU, axisV));
    if (dot(axisN, ray) < 0.0) axisN = -axisN;
    float up = dot(axisN, viewUp);
    vec2 at = uv * vec2(128.0, high);

    vec3 low = vec3(0.0);
    vec3 top = vec3(0.0);
    if (at.y > 3.0 && at.y < 19.0 && at.x > 3.0 && at.x < 62.0) {
        // Floor. The underside has the same shape but faces down.
        if (up < 0.3) return vec2(0.0);
        float start = at.x < 32.5 ? 3.0 : 34.0;
        low = vec3(start - 2.0, 1.0, 0.0);
        top = vec3(start + 30.0, 21.0, 6.0 + FPP_HULL_CREST);
    } else if (at.y > 19.0 && at.y < 51.0) {
        float row = 19.0 + 8.0 * floor((at.y - 19.0) / 8.0);
        bool stern = row < 20.0;
        bool bow = !stern && row < 28.0;
        float size = stern ? 18.0 : (bow ? 16.0 : 28.0);
        float depth = stern || bow ? 28.0 : 16.0;
        if (at.x < 2.0 || at.x > 2.0 + size) return vec2(0.0);
        float side = stern ? 1.0 : 2.0;
        low = vec3(2.0 - side, row + 2.0 - FPP_HULL_CREST, 0.0);
        top = vec3(2.0 + size + side, row + 8.0, depth + 2.0);
        if (at.y < row + 2.0) {
            // Rim. The inner edge joins the inner wall in the texture.
            if (up < 0.3) return vec2(0.0);
            low = vec3(low.x, row, 0.0);
            top = vec3(top.x, row + depth + 4.0, FPP_HULL_CREST);
        }
    } else if (chest && at.x < 48.0 && ((at.y > 88.0 && at.y < 96.0) || (at.y > 71.0 && at.y < 75.0))) {
        // Chest and lid sides. The front looks towards the bow.
        float base = at.y > 88.0 ? 96.0 : 83.0;
        low = vec3(-2.0, base - 6.0 - FPP_HULL_CREST, 0.0);
        top = vec3(30.0, base, 4.0);
        if (at.x > 36.0) {
            low.x = 32.0;
            top = vec3(52.0, base, 2.0);
        } else if (at.x > 24.0) {
            low.x = 6.0;
            top.x = 38.0;
        } else if (at.x > 12.0) {
            low.x = 8.0;
            top = vec3(28.0, base, 18.0);
        }
    } else if (chest && at.x > 12.0 && at.x < 24.0 && at.y > 59.0 && at.y < 71.0) {
        // Lid.
        low = vec3(8.0, 57.0, 0.0);
        top = vec3(28.0, 89.0, FPP_HULL_CREST - 6.0);
    } else if (chest && at.x < 4.0 && at.y > 60.0 && at.y < 64.0) {
        // Lock.
        bool front = at.x > 1.0 && at.x < 3.0;
        low = vec3(front ? -8.0 : -14.0, 63.0 - FPP_HULL_CREST, 0.0);
        top = vec3(front ? 12.0 : 18.0, 69.0, front ? 17.0 : 9.0);
    } else if (chest && at.x > 1.0 && at.x < 3.0 && at.y > 59.0 && at.y < 60.0) {
        low = vec3(-8.0, 45.0, 0.0);
        top = vec3(12.0, 77.0, FPP_HULL_CREST - 3.0);
    } else {
        return vec2(0.0);
    }

    // Surfaces above the allowance hide nothing.
    if (top.z <= 0.0 || at.y < low.y) return vec2(0.0);
    vec3 local = vec3(at.x, at.y, 0.0);
    vec3 way = vec3(dot(ray, axisU), dot(ray, axisV), dot(ray, axisN));
    float reach = 48.0;
    if (abs(way.x) > 1.0e-5) reach = min(reach, ((way.x > 0.0 ? top.x : low.x) - local.x) / way.x);
    if (abs(way.y) > 1.0e-5) reach = min(reach, ((way.y > 0.0 ? top.y : low.y) - local.y) / way.y);
    if (abs(way.z) > 1.0e-5) reach = min(reach, ((way.z > 0.0 ? top.z : low.z) - local.z) / way.z);
    return vec2(1.0, max(reach, 0.0) / 16.0);
}
