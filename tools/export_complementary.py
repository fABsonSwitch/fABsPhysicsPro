"""Enable the Classic V3 water hooks on verified local Complementary r5.10.1 packs."""
import argparse
from pathlib import Path
import struct
from zipfile import ZipFile, ZIP_DEFLATED

from export_bliss import ENTRY, ROOT, open_water

PROFILES = {
    "442213430efb8b9b5e9b4b9f392b32c81a10dcbb2582ae8ea399ad4b2371e1a1": "complementary-reimagined-r5.10.1",
    "dcf7d12682d69a63e19179ada2555c2b82e735df14dfb4390f14d987ea6e7877": "complementary-unbound-r5.10.1",
}
CLOCK = "shaders/world0/deferred7."
PRIVATE = "shaders/program/fpp_water.glsl"
PROPERTIES = "shaders/shaders.properties"
PROGRAM = "shaders/program/gbuffers_water.glsl"

# The hook receives gl_Vertex before the program assigns its mat varying.
# Bedrock terrain vertices are chunk-relative with world-aligned axes.
VERTEX = """
bool fppMarked;
vec4 physics_oceanVertex(vec4 vertex) {
    fppDepth = 0.0;
    fppMarked = false;
    if (int(mc_Entity.x + 0.5) != 32000) return vertex;
    float clearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;
    if (clearance < 0.0 || clearance > 32.0) return vertex;
    vec3 point = (gbufferModelViewInverse * gl_ModelViewMatrix * vertex).xyz + cameraPosition;
    if (abs(fract(point.y) - 0.888) >= 0.05) return vertex;
    fppMarked = true;
    fppDepth = max(0.0, (clearance - 2.0) / 32.0);
    if (fppDepth > 0.0) vertex.y += fppOpenWater(point.xz, 13).y;
    return vertex;
}
"""

# The pack consumes only these two fields of the V3 result. Retain its own
# shoreline foam and return no extra simulation foam without a real foam map.
FRAGMENT = """
struct PhysicsOceanData {
    vec3 normal;
    float foam;
};
PhysicsOceanData physics_oceanFragment() {
    PhysicsOceanData result = PhysicsOceanData(vec3(0.0, 1.0, 0.0), 0.0);
    if (mat != 32000) return result;
    result.normal = normalize(mat3(gbufferModelViewInverse) * normal);
    if (fppDepth > 0.0 && abs(result.normal.y) > 0.9995) {
        vec3 slope = fppOpenWater(playerPos.xz + cameraPosition.xz, FPP_DETAIL);
        result.normal = normalize(vec3(slope.x, 0.6, slope.z));
    }
    return result;
}
"""


def _once(body, anchor, replacement):
    if body.count(anchor) != 1:
        raise ValueError("Unexpected Complementary water program layout")
    return body.replace(anchor, replacement)


def export(source, destination, *, origin=(0, 0), detail=1.0):
    import shader_profile

    if len(origin) != 2 or any(type(x) is not int or abs(x) > 30000000 for x in origin):
        raise ValueError("Invalid wave origin")
    if not 0 <= detail <= 1:
        raise ValueError("Detail must be in [0,1]")
    defines = f"""
#define PHYSICS_OCEAN_V3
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
        if digest not in PROFILES or shader_profile._tag(src.comment):
            raise ValueError("Expected an unmodified Complementary r5.10.1 shader tree")
        if (any(n.casefold().startswith((CLOCK, PRIVATE)) for n in src.namelist())
                or any("colortex22" in text for text in files.values())):
            raise ValueError("Reserved stage or texture already in use")
        ocean = open_water((ROOT / "shaders/classic_ocean.glsl").read_text(encoding="utf-8"))
        ocean = ocean.replace("texelFetch2D(", "texelFetch(")
        body = _once(files[PROGRAM], '#include "/lib/common.glsl"',
                     '#include "/lib/common.glsl"\n' + ocean)
        fragment, vertex = body.split("#ifdef VERTEX_SHADER")
        main = "void main()"
        body = (_once(fragment, main, FRAGMENT + main) + "#ifdef VERTEX_SHADER"
                + _once(vertex, main, VERTEX + main))
        # Do not let the pack apply a second displacement to depth-tagged vertices.
        wave = "DoWave(position.xyz, mat);"
        body = _once(body, wave, "if (!fppMarked) " + wave)
        changes = {
            PRIVATE: body,
            PROPERTIES: files[PROPERTIES] + "\nsize.buffer.colortex22 = 2 1\n",
            CLOCK+"fsh": (ROOT / "shaders/ocean_clock.fsh").read_text(encoding="utf-8"),
            CLOCK+"vsh": """#version 400 compatibility
void main() {
    gl_Position = vec4(2.0 * gl_Vertex.xy - vec2(1.0), 0.0, 1.0);
}
""",
        }
        for stage in ("vsh", "fsh"):
            changes[ENTRY+stage] = _once(files[ENTRY+stage], '#include "/program/gbuffers_water.glsl"',
                                         defines + '#include "/program/fpp_water.glsl"')
        with ZipFile(destination, "x", compression=ZIP_DEFLATED) as dst:
            dst.comment = b"FPP-complementary" + struct.pack("<ii", *origin) + b"fABsPhysicsPro/Bliss-depth-v2"
            for name in src.namelist():
                dst.writestr(name, changes.pop(name) if name in changes else src.read(name))
            for name, data in changes.items():
                dst.writestr(name, data)



def _advanced(files, defines, ocean, foam):
    defines = "#define PHYSICS_OCEAN_V3\n" + defines
    body = _once(files[PROGRAM], '#include "/lib/common.glsl"',
                 '#include "/lib/common.glsl"\n' + ocean)
    fragment, vertex = body.split("#ifdef VERTEX_SHADER")
    vertex_hook = _once(VERTEX, "fppDepth = 0.0;", "fppFftPoint = vec2(0.0);\n    fppDepth = 0.0;")
    vertex_hook = _once(vertex_hook, "if (fppDepth > 0.0) vertex.y += fppOpenWater(point.xz, 13).y;",
                        """fppFftPoint = point.xz - FPP_ORIGIN;
    vertex.xyz += fppFftVertex(fppFftPoint, fppDepth);""")
    fragment_hook = _once(FRAGMENT, """vec3 slope = fppOpenWater(playerPos.xz + cameraPosition.xz, FPP_DETAIL);
        result.normal = normalize(vec3(slope.x, 0.6, slope.z));""", """float history;
        result.normal = fppFftNormal(fppFftPoint, fppDepth, history);
#ifdef FPP_FFT_FOAM
        result.foam = fppFftCoverage(fppFftPoint, history, fppDepth);
#endif""")
    main = "void main()"
    body = (_once(fragment, main, fragment_hook + main) + "#ifdef VERTEX_SHADER"
            + _once(vertex, main, vertex_hook + main))
    wave = "DoWave(position.xyz, mat);"
    changes = {PRIVATE: _once(body, wave, "if (!fppMarked) " + wave)}
    for stage in ("vsh", "fsh"):
        changes[ENTRY+stage] = _once(files[ENTRY+stage], '#include "/program/gbuffers_water.glsl"',
                                     defines + '#include "/program/fpp_water.glsl"')
    return changes


def export_advanced(source, destination, **options):
    from advanced_water import export_pack
    return export_pack(source, destination, PROFILES, b"FPP-complementary", _advanced, **options)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0, 0))
    parser.add_argument("--detail", type=float, default=1.0)
    args = parser.parse_args()
    export(args.source, args.destination, origin=args.origin, detail=args.detail)
