// Overworld particle vertex stage only. All UV coordinates are normalized.
layout(rgba32f) uniform writeonly image2D fppRippleInbox;
uniform int frameCounter;

bool fppReceiveRipple() {
    vec4 code = floor(gl_Color * 255.0 + 0.5);
    if (code.r != 251.0 || code.g < 131.0 || code.g > 133.0 ||
        code.a < 128.0 || code.b < 1.0) return false;
    vec2 encoded = gl_MultiTexCoord0.xy * 2048.0;
    vec2 integerUV = floor(encoded + 0.5);
    vec2 cell = floor(integerUV * 0.5);
    vec2 corner = integerUV - 2.0 * cell;
    if (any(lessThan(cell, vec2(0.0, 1.0))) || any(greaterThan(cell, vec2(1023.0))) ||
        any(greaterThan(abs(encoded - integerUV), vec2(0.16))) ||
        floor(cell.x / 512.0) != mod(code.a, 2.0)) return false;
    if (corner.x < 0.5 && corner.y < 0.5) {
        vec3 view = (gl_ModelViewMatrix * gl_Vertex).xyz;
        vec3 world = (gbufferModelViewInverse * vec4(view, 1.0)).xyz + cameraPosition;
        ivec2 address = ivec2(int(cell.x), 0);
        imageStore(fppRippleInbox, address, vec4(world, cell.y / 64.0));
        imageStore(fppRippleInbox, address + ivec2(0, 1),
                   vec4(-code.b / 255.0, code.g - 131.0, code.a, float(frameCounter) + 1.0));
    }
    return true;
}
