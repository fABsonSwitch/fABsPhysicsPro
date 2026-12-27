"""Create a private Classic water overlay for MakeUp Ultra Fast 9.6b."""
from export_bliss import ENTRY
from export_spooklementary import classic_overlay, include, once, run_cli

PROFILES = {
    "16d3fc045cc56afa1c44d41265150ab9d22c03c154f040a20e3d6d5f17d275d3": "makeup-ultrafast-9.6b",
}
POSITION = "shaders/src/position_vertex_water.glsl"
PRIVATE_VERTEX = "shaders/common/fpp_makeup_vertex.glsl"
PRIVATE_FRAGMENT = "shaders/common/fpp_makeup_fragment.glsl"

VERTEX = """
    fppDepth = 0.0;
    float fppClearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;
    if (mc_Entity.x == ENTITY_WATER && fppClearance > 2.0 && fppClearance <= 32.0
            && abs(fract(worldposition.y) - 0.888) < 0.05) {
        fppDepth = (fppClearance - 2.0) / 32.0;
        float fppHeight = fppOpenWater(worldposition.xz, 13).y;
        position.y += fppHeight;
        worldposition.y += fppHeight;
        viewSpacePos4D.xyz += gbufferModelView[1].xyz * fppHeight;
        fragposition = viewSpacePos4D.xyz;
        gl_Position = gl_ProjectionMatrix * viewSpacePos4D;
    } else {
        gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;
    }
"""

FRAGMENT = """
    vec3 waterNormalBase = vec3(0.0, 0.0, 1.0);
    if (blockType > 2.5) {
        if (fppDepth > 0.0 && abs(dot(waterNormal, upVector)) > 0.9995) {
            vec3 slope = fppOpenWater(worldposition.xz, FPP_DETAIL);
            vec3 wave = mat3(gbufferModelView) * normalize(vec3(slope.x, 1.4, slope.z));
            if (dot(wave, waterNormal) < 0.0) wave = -wave;
            waterNormalBase = vec3(dot(wave, tangent), dot(wave, binormal), dot(wave, waterNormal));
        }
        #ifndef VANILLA_WATER
        else {
            waterNormalBase = normal_waves(worldposition.xzy);
        }
        #endif
    }
"""


def _adapt(files, defines, ocean):
    # GLSL 120 has no texelFetch. Sample the exact centres of the 2x1 clock
    # with explicit LOD in both stages using the pack's enabled extension.
    ocean = once(ocean, "texelFetch2D(colortex22, ivec2(0), 0)",
                 "texture2DLod(colortex22, vec2(0.25, 0.5), 0.0)")
    ocean = once(ocean, "texelFetch2D(colortex22, ivec2(1, 0), 0)",
                 "texture2DLod(colortex22, vec2(0.75, 0.5), 0.0)")
    position = once(files[POSITION], "gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;", VERTEX)
    result = {}
    for ext, name, target in (("vsh", "vertex", PRIVATE_VERTEX), ("fsh", "fragment", PRIVATE_FRAGMENT)):
        program = "shaders/common/water_blocks_" + name + ".glsl"
        result[ENTRY+ext] = once(files[ENTRY+ext], include(program), defines + include(target))
        body = files[program].replace("\r\n", "\n")
        if ext == "vsh":
            body = once(body, include(POSITION), position)
        else:
            # The pack normally declares this only for some shadow options.
            matrix = "uniform mat4 gbufferModelView;"
            body = once(body, matrix, "")
            ocean = matrix + "\n" + ocean
            begin = body.index("#ifdef VANILLA_WATER", body.index("void main()"))
            end = body.index("vec3 surfaceNormal;", begin)
            if body[begin:end].count("normal_waves(") != 1:
                raise ValueError("Unexpected MakeUp normal calculation")
            body = body[:begin] + FRAGMENT + body[end:]
        result[target] = once(body, "void main()", ocean + "\nvoid main()")
    return result


def export(source, destination, *, origin=(0, 0), detail=1.0):
    classic_overlay(source, destination, origin, detail, PROFILES, b"FPP-makeup", _adapt)


if __name__ == "__main__":
    run_cli(export, __doc__)
