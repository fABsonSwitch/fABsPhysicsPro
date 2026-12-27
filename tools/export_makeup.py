"""Create a private Classic or FFT water overlay for MakeUp Ultra Fast 9.6b."""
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


def _adapt(files, defines, ocean, foam=None):
    vertex, fragment = VERTEX, FRAGMENT
    if foam is None:
        # GLSL 120 has no texelFetch. Sample the exact centres of the 2x1 clock.
        ocean = once(ocean, "texelFetch2D(colortex22, ivec2(0), 0)",
                     "texture2DLod(colortex22, vec2(0.25, 0.5), 0.0)")
        ocean = once(ocean, "texelFetch2D(colortex22, ivec2(1, 0), 0)",
                     "texture2DLod(colortex22, vec2(0.75, 0.5), 0.0)")
    else:
        vertex = "fppFftPoint = worldposition.xz - FPP_ORIGIN;\n" + vertex
        vertex = once(vertex, """float fppHeight = fppOpenWater(worldposition.xz, 13).y;
        position.y += fppHeight;
        worldposition.y += fppHeight;
        viewSpacePos4D.xyz += gbufferModelView[1].xyz * fppHeight;""",
                      """vec3 fppShift = fppFftVertex(fppFftPoint, fppDepth);
        position.xyz += fppShift;
        worldposition.xyz += fppShift;
        viewSpacePos4D.xyz += mat3(gbufferModelView) * fppShift;""")
        sample = """float fppHistory;
            vec3 wave = mat3(gbufferModelView) * fppFftNormal(fppFftPoint, fppDepth, fppHistory);"""
        if foam:
            fragment = "float fppCoverage = 0.0;\n" + fragment
            sample += "\n            fppCoverage = fppFftCoverage(fppFftPoint, fppHistory, fppDepth);"
        fragment = once(fragment, """vec3 slope = fppOpenWater(worldposition.xz, FPP_DETAIL);
            vec3 wave = mat3(gbufferModelView) * normalize(vec3(slope.x, 1.4, slope.z));""", sample)
    position = once(files[POSITION], "gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;", vertex)
    result = {}
    for ext, name, target in (("vsh", "vertex", PRIVATE_VERTEX), ("fsh", "fragment", PRIVATE_FRAGMENT)):
        program = "shaders/common/water_blocks_" + name + ".glsl"
        result[ENTRY+ext] = once(files[ENTRY+ext], include(program), defines + include(target))
        if foam is not None:
            # FFT uses texelFetch and the foam noise uses unsigned integers.
            result[ENTRY+ext] = once(result[ENTRY+ext], "#version 120", "#version 130")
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
            body = body[:begin] + fragment + body[end:]
            if foam:
                anchor = '#include "/src/finalcolor.glsl"'
                body = once(body, anchor, """
    if (fppCoverage > 0.0) {
        vec3 fppLight = max(realLight, vec3(0.0));
        blockColor = mix(blockColor, vec4(fppLight, 1.0), min(1.0, fppCoverage));
    }
    """ + anchor)
        result[target] = once(body, "void main()", ocean + "\nvoid main()")
    return result


def export(source, destination, *, origin=(0, 0), detail=1.0):
    classic_overlay(source, destination, origin, detail, PROFILES, b"FPP-makeup", _adapt)


def export_advanced(source, destination, *, origin=(0, 0), heading=122., resolution=256,
                    foam_jar=None, foam_amount=.8, foam_opacity=.5):
    from advanced_water import export_pack
    return export_pack(source, destination, PROFILES, b"FPP-makeup", _adapt,
                       origin=origin, heading=heading, resolution=resolution, foam_jar=foam_jar,
                       foam_amount=foam_amount, foam_opacity=foam_opacity)


if __name__ == "__main__":
    run_cli(export, __doc__, export_advanced)
