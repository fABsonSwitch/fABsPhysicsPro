"""Create a private Classic or FFT water overlay for Spooklementary 2.0.4."""
import argparse
from pathlib import Path
import struct
from zipfile import ZipFile, ZIP_DEFLATED

from export_bliss import ENTRY, ROOT, open_water

PROFILES = {
    "d3fa2b3db92ee92e0ff1a0b2b81a81d204c42e191c0287b3241bc4a30d27972f": "spooklementary-2.0.4",
}
CLOCK = "shaders/world0/deferred7."
PROPERTIES = "shaders/shaders.properties"
PRIVATE = "shaders/program/fpp_spooklementary.glsl"
PRIVATE_WATER = "shaders/program/fpp_spooklementary_water.glsl"
PRIVATE_IPBR = "shaders/program/fpp_spooklementary_ipbr.glsl"
PROGRAM = "shaders/program/gbuffers_water.glsl"
MATERIAL = "shaders/lib/materials/specificMaterials/translucents/water.glsl"
IPBR = "shaders/lib/materials/materialHandling/translucentIPBR.glsl"


def once(body, key, value):
    if body.count(key) != 1:
        raise ValueError(f"Unexpected shader layout at {key!r}")
    return body.replace(key, value)


def include(name):
    return '#include "' + name.removeprefix("shaders") + '"'


def classic_overlay(source, destination, origin, detail, profiles, prefix, adapt):
    """Shared local ZIP safeguards, depth bridge and clock for both layouts."""
    import shader_profile

    if len(origin) != 2 or any(type(x) is not int or abs(x) > 30000000 for x in origin):
        raise ValueError("Invalid wave origin")
    if not 0 <= detail <= 1:
        raise ValueError("Detail must be in [0,1]")
    defines = f"""
#define FPP_CLASSIC_SURFACE
#define FPP_DEPTH
#define FPP_HEIGHT 1.0
#define FPP_SPEED 1.0
#define FPP_HORIZONTAL 1.0
#define FPP_DETAIL {13 + int(detail * 35)}
#define FPP_ORIGIN vec2({origin[0]}.0, {origin[1]}.0)
"""
    with ZipFile(source) as src:
        files, digest = shader_profile._read(src)
        if digest not in profiles or shader_profile._tag(src.comment):
            raise ValueError("Expected an unmodified shader tree for " + ", ".join(profiles.values()))
        if any("colortex22" in text for text in files.values()):
            raise ValueError("Reserved clock texture already used")
        ocean = open_water((ROOT / "shaders/classic_ocean.glsl").read_text(encoding="utf-8"))
        changes = adapt(files, defines, ocean)
        changes.update({
            PROPERTIES: files[PROPERTIES] + "\nsize.buffer.colortex22 = 2 1\n",
            CLOCK+"fsh": (ROOT / "shaders/ocean_clock.fsh").read_text(encoding="utf-8"),
            CLOCK+"vsh": """#version 400 compatibility
void main() {
    gl_Position = vec4(2.0 * gl_Vertex.xy - vec2(1.0), 0.0, 1.0);
}
""",
        })
        added = set(changes) - {PROPERTIES, ENTRY+"vsh", ENTRY+"fsh"}
        if any(n.casefold() in added or n.casefold().startswith(CLOCK) for n in src.namelist()):
            raise ValueError("Reserved program path already used")
        with ZipFile(destination, "x", compression=ZIP_DEFLATED) as dst:
            dst.comment = prefix + struct.pack("<ii", *origin) + b"fABsPhysicsPro/Bliss-depth-v2"
            for name in src.namelist():
                dst.writestr(name, changes.pop(name) if name in changes else src.read(name))
            for name, body in changes.items():
                dst.writestr(name, body)


VERTEX = """
    fppDepth = 0.0;
    float fppClearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;
    bool fppMarked = mat == 32000 && fppClearance >= 0.0 && fppClearance <= 32.0
        && abs(fract(position.y + cameraPosition.y) - 0.888) < 0.05;
    if (fppMarked) {
        fppDepth = max(0.0, (fppClearance - 2.0) / 32.0);
        if (fppDepth > 0.0) position.y += fppOpenWater(position.xz + cameraPosition.xz, 13).y;
    }
"""

FRAGMENT = """
    bool fppSurface = mat == 32000 && fppDepth > 0.0 && abs(NdotU) > 0.9995;
    vec2 normalMed = vec2(0.0), normalSmall = vec2(0.0);
    if (fppSurface) {
        vec3 slope = fppOpenWater(playerPos.xz + cameraPosition.xz, FPP_DETAIL);
        normalM = mat3(gbufferModelView) * normalize(vec3(slope.x, 1.4, slope.z));
        if (dot(normalM, geoNormal) < 0.0) normalM = -normalM;
        fresnel = clamp(1.0 + dot(normalM, nViewPos), 0.0, 1.0);
        fresnelM = pow3(fresnel);
        fresnel2 = pow2(fresnel);
        fresnel4 = pow2(fresnel2);
        noGeneratedNormals = true;
    } else {
"""


def _adapt(files, defines, ocean, foam=None):
    # Both the IPBR and custom-material routes reach the same water include.
    # Keep the originals intact for all other programs and dimensions.
    material = files[MATERIAL].replace("\r\n", "\n")
    vertex, fragment = VERTEX, FRAGMENT
    if foam is not None:
        vertex = "fppFftPoint = position.xz + cameraPosition.xz - FPP_ORIGIN;\n" + vertex
        vertex = once(vertex, "position.y += fppOpenWater(position.xz + cameraPosition.xz, 13).y;",
                      "position.xyz += fppFftVertex(fppFftPoint, fppDepth);")
        sample = """float fppHistory;
        normalM = mat3(gbufferModelView) * fppFftNormal(fppFftPoint, fppDepth, fppHistory);"""
        if foam:
            fragment = "float fppCoverage = 0.0;\n" + fragment
            sample += "\n        fppCoverage = fppFftCoverage(fppFftPoint, fppHistory, fppDepth);"
            # Add breaking crests after the material's shore foam, before lighting.
            anchor = "reflectMult *= 0.5 + 0.5 * NdotUmax0;"
            material = once(material, anchor, """
    if (fppCoverage > 0.0) {
        float fppOpacity = min(1.0, fppCoverage);
        color = mix(color, vec4(0.9, 0.95, 1.05, 1.0), fppOpacity);
        reflectMult *= 1.0 - fppOpacity;
    }
    """ + anchor)
        fragment = once(fragment, """vec3 slope = fppOpenWater(playerPos.xz + cameraPosition.xz, FPP_DETAIL);
        normalM = mat3(gbufferModelView) * normalize(vec3(slope.x, 1.4, slope.z));""", sample)
    start = "#if WATER_STYLE >= 2 || RAIN_PUDDLES >= 1 && WATER_STYLE == 1 && WATER_MAT_QUALITY >= 2"
    for size in ("normalMed", "normalSmall"):
        material = once(material, "vec2 " + size + " =", size + " =")
    material = once(material, start, fragment + start)
    end = "fresnel = clamp(1.0 + dot(normalM, nViewPos), 0.0, 1.0);\n        #endif\n    #endif"
    material = once(material, end, end + "\n    }")
    material = once(material, "vec3 lightNormal = normalize(",
                    "vec3 lightNormal = fppSurface ? normalM : normalize(")
    program = files[PROGRAM]
    program = once(program, include(IPBR), include(PRIVATE_IPBR))
    program = once(program, include(MATERIAL), include(PRIVATE_WATER))
    ipbr = once(files[IPBR], include(MATERIAL), include(PRIVATE_WATER))
    program = once(program, '#include "/lib/common.glsl"',
                   '#include "/lib/common.glsl"\n' + ocean.replace("texelFetch2D(", "texelFetch("))
    program = once(program, "playerPos = position.xyz;", vertex + "    playerPos = position.xyz;")
    program = once(program, "DoWave(position.xyz, mat);", "if (!fppMarked) DoWave(position.xyz, mat);")
    result = {PRIVATE: program, PRIVATE_IPBR: ipbr, PRIVATE_WATER: material}
    for stage in ("vsh", "fsh"):
        result[ENTRY+stage] = once(files[ENTRY+stage], include(PROGRAM), defines + include(PRIVATE))
    return result


def export(source, destination, *, origin=(0, 0), detail=1.0):
    classic_overlay(source, destination, origin, detail, PROFILES, b"FPP-spooklementary", _adapt)


def export_advanced(source, destination, *, origin=(0, 0), heading=122., resolution=256,
                    foam_jar=None, foam_amount=.8, foam_opacity=.5):
    from advanced_water import export_pack
    return export_pack(source, destination, PROFILES, b"FPP-spooklementary", _adapt,
                       origin=origin, heading=heading, resolution=resolution, foam_jar=foam_jar,
                       foam_amount=foam_amount, foam_opacity=foam_opacity)


def run_cli(exporter, description, advanced):
    from export_bliss import foam_options
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0, 0))
    parser.add_argument("--detail", type=float)
    parser.add_argument("--fft", action="store_true")
    parser.add_argument("--heading", type=float)
    parser.add_argument("--resolution", type=int, choices=(64, 128, 256))
    parser.add_argument("--foam-jar", type=Path, help="Private v190b FFT foam source")
    foam_options(parser)
    args = parser.parse_args()
    if args.fft:
        if args.detail is not None:
            parser.error("--detail applies only to Classic water")
        print(advanced(args.source, args.destination, origin=args.origin,
                       heading=122. if args.heading is None else args.heading,
                       resolution=args.resolution or 256, foam_jar=args.foam_jar,
                       foam_amount=args.foam_amount, foam_opacity=args.foam_opacity))
    else:
        if (args.heading is not None or args.resolution is not None or args.foam_jar or
                (args.foam_amount, args.foam_opacity) != (.8, .5)):
            parser.error("FFT options require --fft")
        exporter(args.source, args.destination, origin=args.origin,
                 detail=1.0 if args.detail is None else args.detail)


if __name__ == "__main__":
    run_cli(export, __doc__, export_advanced)
