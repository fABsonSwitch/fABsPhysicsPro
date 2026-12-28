"""Create a private Classic or FFT water overlay for MakeUp Ultra Fast 9.6b."""
from export_bliss import ENTRY
from export_spooklementary import classic_overlay, include, once, run_cli

PROFILES = {
    "16d3fc045cc56afa1c44d41265150ab9d22c03c154f040a20e3d6d5f17d275d3": "makeup-ultrafast-9.6b",
}
POSITION = "shaders/src/position_vertex_water.glsl"
PRIVATE_VERTEX = "shaders/common/fpp_makeup_vertex.glsl"
PRIVATE_FRAGMENT = "shaders/common/fpp_makeup_fragment.glsl"
SOLID_VERTEX = "shaders/common/solid_blocks_vertex.glsl"


def separate_ao(files, properties):
    """Keep Arke's water clearance byte separate from RGB on Advanced packs."""
    anchor = '#include "/src/light_vertex.glsl"'
    # The same solid vertex source also renders hands, entities and particles.
    # Only terrain gets vertex AO. MakeUp disables vanilla AO under its SSAO.
    solid = once(files[SOLID_VERTEX], anchor, anchor + """
    #ifdef GBUFFER_TERRAIN
        #if AO == 0
            tintColor.rgb *= gl_Color.a;
        #endif
        tintColor.a = 1.0;
    #endif""")
    return {"shaders/shaders.properties": once(properties, "separateAo = false", "separateAo = true"),
            SOLID_VERTEX: solid}

def native_water(vertex):
    """Use the same source classification for displacement and water shading."""
    start = """if (mc_Entity.x == ENTITY_WATER && fppClearance > 2.0 && fppClearance <= 32.0
            && abs(fract(worldposition.y) - 0.888) < 0.05) {"""
    vertex = once(vertex, start, """// Bedrock source vertices carry clearance in the alpha byte. Some
    // material tables leave the Java block ID unset. Require both the tag
    // and the source-height signature before recovering an unclassified face.
    bool fppSourceY = abs(fract(worldposition.y) - 0.888) < 0.05
                   || abs(fract(gl_Vertex.y) - 0.888) < 0.05;
    bool fppTagged = fppClearance >= 0.0 && fppClearance <= 32.0 && fppSourceY;
    bool fppWater = mc_Entity.x == ENTITY_WATER ||
                    (fppTagged && mc_Entity.x != ENTITY_STAINED && mc_Entity.x != ENTITY_PORTAL);
    if (fppWater && fppTagged && fppClearance > 2.0) {""")
    return once(vertex, "if(mc_Entity.x == ENTITY_WATER) {  // Water", "if(fppWater) {  // Water")


def measured_depth(vertex):
    """Recover a missing alpha tag from the same opaque depth MakeUp samples.

    This applies to the four-texel 3LR adapter only. The fourth texel carries
    the live signal flag. Vanilla or disabled oceans never enable this branch.
    """
    vertex = once(vertex, "uniform sampler2D colortex22;", """uniform sampler2D colortex22;
uniform sampler2D depthtex1;""")
    gate = "if (fppWater && fppTagged && fppClearance > 2.0) {"
    return once(vertex, gate, """// Only a tagged live clock can rescue a missing depth channel. Work
    // in world-up distance, not ray length: grazing views of shallow water
    // must not gain large waves just because the bottom is far ahead.
    if(!fppTagged && fppSourceY && mc_Entity.x==ENTITY_WATER && isEyeInWater==0) {
        vec4 status=texelFetch(colortex22,ivec2(3,0),0);
        vec4 clip=gl_ProjectionMatrix*viewSpacePos4D;
        if(status.z==1.0 && status.w==752.0 && clip.w>0.0 &&
           texelFetch(colortex22,ivec2(0),0).w==619.0) {
            vec2 ndc=clip.xy/clip.w;
            vec2 sampleNdc=ndc;
            #if AA_TYPE > 1
            sampleNdc+=taaOffset;
            #endif
            if(all(lessThan(abs(sampleNdc),vec2(1.0)))) {
                float z=texture2DLod(depthtex1,sampleNdc*0.5+0.5,0.0).r;
                vec4 floorView=gbufferProjectionInverse*vec4(ndc,z*2.0-1.0,1.0);
                if(z>0.0 && z<1.0 && floorView.w>0.0) {
                    vec3 gap=viewSpacePos4D.xyz-floorView.xyz/floorView.w;
                    float below=(mat3(gbufferModelViewInverse)*gap).y;
                    fppClearance=clamp(below,0.0,32.0);
                    fppTagged=fppClearance>2.0;
                }
            }
        }
    }
    """ + gate)


def fft_reflections(fragment):
    """Use FFT normals directly in view space, preserving MakeUp refraction."""
    fragment = once(fragment, "float fppCoverage = 0.0;", """float fppCoverage = 0.0;
    vec3 fppViewNormal=vec3(0.0);
    bool fppWaveSurface=false;""")
    fragment = once(fragment, "if (dot(wave, waterNormal) < 0.0) wave = -wave;", """
            if (dot(wave, waterNormal) < 0.0) wave = -wave;
            // get_normals attenuates the tangent-space map by the view angle.
            // The FFT already contains the slope and the cascade distance fade.
            fppViewNormal=normalize(wave);
            fppWaveSurface=true;""")
    fragment = once(fragment, "surfaceNormal = get_normals(waterNormalBase, fragposition);",
                    "surfaceNormal = fppWaveSurface ? fppViewNormal : get_normals(waterNormalBase, fragposition);")
    return once(fragment,
                "blockColor = mix(blockColor, vec4(fppLight, 1.0), min(1.0, fppCoverage));",
                """float opacity=clamp(fppCoverage,0.0,1.0);
        // Keep the original physical coverage. The enabled daylight boost
        // operates only on that existing mask, including its zero settings.
        vec4 clockInfo=texelFetch(colortex22,ivec2(1,0),0);
        if(clockInfo.w>=0.0 && fppDepth>0.0) {
            float noon=abs(clockInfo.x-6000.0);
            float daylight=1.0-smoothstep(5500.0,7700.0,min(noon,24000.0-noon));
            float uncovered=1.0-opacity;
            opacity=mix(opacity,1.0-uncovered*uncovered*uncovered,daylight);
            fppLight*=mix(1.0,2.4,daylight);
        }
        blockColor=mix(blockColor,vec4(fppLight,1.0),opacity);""")


def arke_water_entries(files):
    """Keep MakeUp's root fallback paired with its overworld water pipeline.

    Apply to a complete 3LR FFT adaptation, after the deferred passes and
    marker receivers have been assigned. Nether/End keep their own programs.
    """
    import re
    root = "shaders/"
    world = root + "world0/"
    water = {kind + "." + ext for kind in ("gbuffers_water", "gbuffers_textured", "gbuffers_entities")
             for ext in ("fsh", "vsh")}
    deferred = {path[len(world):] for path in files if path.startswith(world)
                and re.fullmatch(r"deferred(?:[4-9]|1[0-4])(?:_[ab])?\.(?:csh|vsh|fsh)", path[len(world):])}
    if len(deferred) != 14 or any(root + name in files for name in deferred):
        raise ValueError("Unexpected MakeUp 3LR deferred layout")
    return {root + name: files[world + name] for name in sorted(water | deferred)}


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
            body = native_water(once(body, include(POSITION), position))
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
                       foam_amount=foam_amount, foam_opacity=foam_opacity, terrain_adapter=separate_ao)


if __name__ == "__main__":
    run_cli(export, __doc__, export_advanced)
