"""Build a local Classic wave overlay for the two known Photon 1.4 layouts."""
import argparse
from pathlib import Path
import struct
from zipfile import ZipFile, ZIP_DEFLATED

from export_bliss import ENTRY, ROOT, open_water
import shader_profile

PRIVATE = "shaders/program/fpp_water."
CLOCK = "shaders/world0/deferred7."
PROPERTIES = "shaders/shaders.properties"
VERTEX = """
    fppDepth = 0.0;
    if (material_mask == MATERIAL_WATER && abs(fract(position_scene.y) - 0.888) < 0.05) {
        float clearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;
        if (clearance > 2.0 && clearance <= 32.0) {
            fppDepth = (clearance - 2.0) / 32.0;
            position_scene.y += fppOpenWater(position_scene.xz, 13).y;
        }
    }
"""
FRAGMENT = """
            bool fppResolved = false;
            if (fppDepth > 0.0 && flat_normal.y > 0.9995) {
                vec2 advected;
                float weight;
                vec3 slope = fppOpenWater(world_pos.xz, FPP_DETAIL, advected, weight);
                if (weight > 0.0) {
                    normal = normalize(vec3(slope.x, 1.4, slope.z));
                    normal_tangent = normal * tbn_fixed;
                    fppResolved = true;
                }
            }
            if (!fppResolved) {
"""


def once(text, key, value):
    if text.count(key) != 1:
        raise ValueError("Unexpected Photon water layout")
    return text.replace(key, value)


def export(source, destination, *, origin=(0, 0), detail=1.0):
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
    ocean = open_water((ROOT / "shaders/classic_ocean.glsl").read_text(encoding="utf-8"))
    ocean = ocean.replace("texelFetch2D(", "texelFetch(")
    with ZipFile(source) as src:
        files, digest = shader_profile._read(src)
        if digest not in shader_profile.PHOTON or shader_profile._tag(src.comment):
            raise ValueError("Expected an unmodified Photon 1.4 or 1.4 3LR shader tree")
        if (any(n.startswith((CLOCK, PRIVATE)) for n in src.namelist()) or
                any("colortex22" in body for body in files.values())):
            raise ValueError("Reserved stage or texture already used")
        changes = {
            PROPERTIES: files[PROPERTIES] + "\nsize.buffer.colortex22 = 2 1\n",
            CLOCK+"fsh": (ROOT / "shaders/ocean_clock.fsh").read_text(encoding="utf-8"),
            CLOCK+"vsh": """#version 400 compatibility
void main() {
    gl_Position = vec4(2.0 * gl_Vertex.xy - vec2(1.0), 0.0, 1.0);
}
""",
        }
        for stage, qualifier in (("vsh", "out"), ("fsh", "in")):
            program = "/program/gbuffers_all_translucent." + stage
            changes[ENTRY+stage] = once(files[ENTRY+stage], f'#include "{program}"',
                                        defines + f'#include "/program/fpp_water.{stage}"')
            body = once(files["shaders"+program], "void main()",
                        ocean.replace("varying float fppDepth", qualifier+" float fppDepth") + "\nvoid main()")
            if stage == "vsh":
                anchor = "    position_scene = position_scene - cameraPosition;"
                body = once(body, anchor, VERTEX + anchor)
            else:
                anchor = "normal = tbn_fixed * normal_tangent;"
                begin = "vec2 coord = -(world_pos * tbn_fixed).xy;"
                body = once(body, begin, FRAGMENT + begin)
                body = once(body, anchor, anchor + "\n            }")
            changes[PRIVATE+stage] = body
        # Retain the Classic v2 depth wire format understood by existing client builds.
        with ZipFile(destination, "x", compression=ZIP_DEFLATED) as dst:
            dst.comment = b"FPP-photon" + struct.pack("<ii", *origin) + b"fABsPhysicsPro/Bliss-depth-v2"
            for name in src.namelist():
                dst.writestr(name, changes.pop(name) if name in changes else src.read(name))
            for name, data in changes.items():
                dst.writestr(name, data)



def _advanced(files, defines, ocean, foam):
    changes = {}
    for stage, qualifier in (("vsh", "out"), ("fsh", "in")):
        program = "/program/gbuffers_all_translucent." + stage
        changes[ENTRY+stage] = once(files[ENTRY+stage], f'#include "{program}"',
                                    defines + f'#include "/program/fpp_water.{stage}"')
        body = once(files["shaders"+program], "void main()",
                    ocean.replace("varying float fppDepth", qualifier+" float fppDepth") + "\nvoid main()")
        if stage == "vsh":
            anchor = "    position_scene = position_scene - cameraPosition;"
            vertex = once(VERTEX, "fppDepth = 0.0;",
                          "fppFftPoint = position_scene.xz - FPP_ORIGIN;\n    fppDepth = 0.0;")
            vertex = once(vertex, "position_scene.y += fppOpenWater(position_scene.xz, 13).y;",
                          "position_scene += fppFftVertex(fppFftPoint, fppDepth);")
            body = once(body, anchor, vertex + anchor)
        else:
            # Keep the original wave code available to unmarked sides only.
            anchor = "normal = tbn_fixed * normal_tangent;"
            begin = "vec2 coord = -(world_pos * tbn_fixed).xy;"
            fragment = """
            if (fppDepth > 0.0 && abs(flat_normal.y) > 0.9995) {
                float history;
                normal = fppFftNormal(fppFftPoint, fppDepth, history);
                normal_tangent = normal * tbn_fixed;
#ifdef FPP_FFT_FOAM
                float coverage = fppFftCoverage(fppFftPoint, history, fppDepth);
                material.albedo = mix(material.albedo, vec3(1.0), coverage);
                fragment_color.a = mix(fragment_color.a, 1.0, coverage);
#endif
            } else {
"""
            body = once(body, begin, fragment + begin)
            body = once(body, anchor, anchor + "\n            }")
        changes[PRIVATE+stage] = body
    return changes


def export_advanced(source, destination, **options):
    from advanced_water import export_pack
    return export_pack(source, destination, shader_profile.PHOTON, b"FPP-photon", _advanced,
                       clock=7, **options)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0, 0))
    parser.add_argument("--detail", type=float, default=1.0)
    args = parser.parse_args()
    export(args.source, args.destination, origin=args.origin, detail=args.detail)
