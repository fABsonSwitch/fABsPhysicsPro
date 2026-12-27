"""Create a local Arke ocean test pack from an installed Bliss 2.1.2 ZIP."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
import struct
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
ENTRY = "shaders/world0/gbuffers_water."
PROGRAM = "shaders/dimensions/all_translucent."
TAG = "FPP_CLASSIC_SURFACE"


def insert_after(source, pattern, addition, expected):
    result, count = re.subn(pattern, lambda m: m.group() + addition, source)
    if count != expected:
        raise ValueError(f"Unexpected Bliss layout ({count} matches, expected {expected})")
    return result


def open_water(kernel):
    declarations = "uniform sampler2D colortex22;\n#ifdef FPP_DEPTH\nvarying float fppDepth;\n#endif\n"
    return """
#ifdef FPP_CLASSIC_SURFACE
""" + declarations + kernel + """
vec3 fppOpenWater(vec2 absoluteXZ, int bands, out vec2 advected, out float weight) {
    vec4 state = texelFetch2D(colortex22, ivec2(0), 0);
    advected = absoluteXZ - FPP_ORIGIN;
    weight = 0.0;
    if (state.w != 127.0) return vec3(0.0);
    weight = 0.9375;
#ifdef FPP_DEPTH
    weight = fppDepth;
#endif
    float fraction = texelFetch2D(colortex22, ivec2(1, 0), 0).z;
    return fppSpectrum(absoluteXZ - FPP_ORIGIN, (state.x + fraction * state.y) * FPP_SPEED,
                       weight, state.z * FPP_HEIGHT, bands, advected);
}
vec3 fppOpenWater(vec2 absoluteXZ, int bands) {
    vec2 unused;
    float weight;
    return fppOpenWater(absoluteXZ, bands, unused, weight);
}
#endif
"""


def skip_replaced_normals(source, count):
    """Avoid the native parallax and normal pass only on depth-adapted flat water."""
    begin = r"vec2\s+TangentNormal\s*=\s*vec2\(0\)\s*;"
    end = r"normal\s*=\s*applyBump\(tbnMatrix,\s*NormalTex.xyz,\s*1\.0\);"
    guard = "#if defined FPP_CLASSIC_SURFACE && defined FPP_DEPTH"
    if "fppFlatOcean" in source:
        raise ValueError("Water normal guard already installed")
    source = insert_after(source, begin, f"""
{guard}
    bool fppFlatOcean = isWater && abs(worldSpaceNormal.y) > 0.9995;
    if (!fppFlatOcean) {{
#endif
""", count)
    return insert_after(source, end, f"""
{guard}
    }}
#endif
""", count)


def adapt(source, stage, count, kernel):
    vertex = stage == "vsh"
    # Limit the adapter to the Overworld terrain water pass. The same file
    # is also included by entity, hand and other dimension programs.
    source = insert_after(source, r'#include "/lib/settings\.glsl"', """
#ifdef FPP_CLASSIC_SURFACE
#undef LARGE_WAVE_DISPLACEMENT
#endif
""", 1)
    code = open_water(kernel)
    if source.count("void main()") != 1:
        raise ValueError("Expected a single water entry point")
    source = source.replace("void main()", code + "\nvoid main()")
    if vertex:
        return insert_after(source, r"vec3 position\s*=\s*mat3\(gl_ModelViewMatrix\)[^;]+;", """
#ifdef FPP_CLASSIC_SURFACE
    #ifdef FPP_DEPTH
        fppDepth = 0.0;
    #endif
    if (mc_Entity.x == 8.0) {
        vec3 fppWorld = (gbufferModelViewInverse * vec4(position, 1.0)).xyz + cameraPosition;
        #ifdef FPP_DEPTH
        if (abs(fract(fppWorld.y) - 0.888) < 0.05) {
        #else
        if (abs(fppWorld.y - 62.89) < 0.14) {
        #endif
            #ifdef FPP_DEPTH
                float clearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;
                if (clearance >= 0.0 && clearance <= 32.0) {
                    fppDepth = max(0.0, (clearance - 2.0) / 32.0);
                }
            #endif
            position += gbufferModelView[1].xyz * fppOpenWater(fppWorld.xz, 13).y;
        }
    }
#endif
""", count)
    source = insert_after(source, r"normal\s*=\s*applyBump\(tbnMatrix,\s*NormalTex.xyz,\s*1\.0\);", """
#ifdef FPP_CLASSIC_SURFACE
    if (isWater && abs(worldSpaceNormal.y) > 0.9995) {
        vec3 fppWorld = (gbufferModelViewInverse * vec4(viewPos, 1.0)).xyz + cameraPosition;
        #ifndef FPP_DEPTH
        if (abs(fppWorld.y - 62.89) < 7.0)
        #endif
        {
            vec2 advected;
            float weight;
            vec3 slope = fppOpenWater(fppWorld.xz, FPP_DETAIL, advected, weight);
            vec3 n = normalize(vec3(slope.x, 1.4, slope.z));
            #ifdef FPP_FOAM
                if (weight > 0.0) {
                    fppCoverage = fppClassicFoam(fppNoise, fppWorld.xz - FPP_ORIGIN, advected,
                         weight, slope.y, n.y, frameTimeCounter, vec2(0.8, 0.5), 1.0);
                }
            #endif
            normal = worldToView(n);
            TangentNormal = n.xz / 6.0 + 0.5;
        }
    }
#endif
""", count)
    return skip_replaced_normals(source, count)


def diagnostic(source, kernel, defines):
    """Optional test pattern. Seven 24-bit values, MSB first, per row."""
    if source.count("void main()") != 1:
        raise ValueError("Unexpected final pass layout")
    header = defines + """
uniform sampler2D colortex22;
uniform int worldTime;
uniform int worldDay;
uniform int frameCounter;
uniform float frameTime;
uniform float rainStrength;
uniform float thunderStrength;
""" + kernel
    pattern = """
    // At x=480 and y=192, black and white cells survive screen capture.
    ivec2 fppPixel = ivec2(gl_FragCoord.xy) - ivec2(480,192);
    if (fppPixel.x >= 0 && fppPixel.x < 1344 && fppPixel.y >= 0 && fppPixel.y < 48) {
        vec4 s = texelFetch2D(colortex22, ivec2(0), 0);
        vec3 p = fppSpectrum(vec2(3.0,-5.0), s.x, 0.9375, s.z, 13);
        vec3 q = fppSpectrum(vec2(3.0,-5.0), s.x, 0.9375, s.z, FPP_DETAIL);
        int cell = fppPixel.x / 8;
        int channel = cell / 24;
        float word = 11184810.0;
        if (channel == 1) word = mod(s.x, 1024.0) * 16384.0;
        if (channel == 2) word = s.y * 1048576.0;
        if (channel == 3) word = s.z * 1048576.0;
        if (channel == 4) word = (p.y + 32.0) * 262144.0;
        if (channel == 5) word = (q.x + 32.0) * 262144.0;
        if (channel == 6) word = (q.z + 32.0) * 262144.0;
        if (fppPixel.y >= 24) {
            if (channel == 0) word = float(worldTime);
            if (channel == 1) word = float(worldDay);
            if (channel == 2) word = float(frameCounter);
            if (channel == 3) word = mod(frameTimeCounter,4096.0) * 4096.0;
            if (channel == 4) word = frameTime * 1048576.0;
            if (channel == 5) word = rainStrength * 1048576.0;
            if (channel == 6) word = thunderStrength * 1048576.0;
        }
        float bitValue = mod(floor(word / exp2(23.0 - mod(float(cell), 24.0))), 2.0);
        gl_FragColor = vec4(vec3(bitValue), 1.0);
        return;
    }
"""
    return insert_after(source.replace("void main()", header + "\nvoid main()"),
                        r"void main\(\)\s*\{", pattern, 1)


def add_hull_mask(src, changed, count):
    # Reserve a separate floating-point buffer in the Overworld entity pass.
    # Store how far water may cover each visible inner surface before it leaves
    # the hull. Outer faces hide nothing, so waves in front of a boat stay.
    for path in src.namelist():
        if path.endswith((".glsl", ".vsh", ".fsh", ".properties")) and b"colortex23" in src.read(path):
            raise ValueError("Bliss color target 23 is already used")
    ids = "shaders/entity.properties"
    props = src.read(ids).decode()
    if "entity.19781=" in props or "entity.19782=" in props:
        raise ValueError("Boat entity mapping already in use")
    woods = "oak spruce birch jungle acacia dark_oak mangrove cherry pale_oak".split()
    names = ["boat", "chest_boat", "minecraft:boat", "minecraft:chest_boat"]
    names.extend(wood + tail for wood in woods for tail in ("_boat", "_chest_boat"))
    changed[ids] = props + "\nentity.19781=" + " ".join(names) + "\n"
    # Rafts have no interior and another texture layout.
    changed[ids] += "entity.19782=bamboo_raft bamboo_chest_raft\n"
    travel, hides = ((ROOT / "shaders" / name).read_text(encoding="utf-8")
                     for name in ("hull_mask.glsl", "hull_water.glsl"))
    for stage in ("vsh", "fsh"):
        entry = "shaders/world0/gbuffers_entities." + stage
        changed[entry] = insert_after(src.read(entry).decode(), "#define ENTITIES",
                                      "\n#define FPP_HULL", 1)
        path = "shaders/dimensions/all_solid." + stage
        text = src.read(path).decode()
        if text.count("void main()") != 1:
            raise ValueError("Unexpected entity shader")
        text = text.replace("void main()", """
#ifdef FPP_HULL
varying float fppHull;
varying vec3 fppHullView;
""" + (travel if stage == "fsh" else "") + """
#endif
void main()""")
        if stage == "vsh":
            point = text.rindex("}")
            text = text[:point] + """
#ifdef FPP_HULL
    fppHull = entityId == 19781 ? 1.0 : (entityId == 19782 ? 0.5 : 0.0);
    fppHullView = (gl_ModelViewMatrix * gl_Vertex).xyz;
#endif
""" + text[point:]
        else:
            targets = "/* RENDERTARGETS:1,8,15,2 */"
            if text.count(targets) != 1:
                raise ValueError("Unexpected entity render targets")
            text = text.replace(targets, """
#ifdef FPP_HULL
    /* RENDERTARGETS:1,8,15,2,23 */
    /*
    const int colortex23Format = RGBA16F;
    const bool colortex23Clear = true;
    const vec4 colortex23ClearColor = vec4(0.0, 0.0, 0.0, 0.0);
    */
#else
    /* RENDERTARGETS:1,8,15,2 */
#endif""")
            text = insert_after(text, r"gl_FragData\[2\] = vec4\(FlatNormals [^;]+;", """
#ifdef FPP_HULL
    vec3 hullView = toScreenSpace(gl_FragCoord.xyz*vec3(texelSize/RENDER_SCALE,1.0)
                                  - vec3(vec2(tempOffset)*texelSize*0.5,0.0));
    vec2 hullMark = vec2(fppHull, 0.0);
    // Derivatives stay outside the branch.
    vec3 hullPx = dFdx(fppHullView), hullPy = dFdy(fppHullView);
    vec2 hullTx = dFdx(lmtexcoord.xy), hullTy = dFdy(lmtexcoord.xy);
    if (fppHull > 0.75) hullMark = fppHullTravel(lmtexcoord.xy, fppHullView,
        vec3(gbufferModelViewInverse[0].y, gbufferModelViewInverse[1].y, gbufferModelViewInverse[2].y),
        hullPx, hullPy, hullTx, hullTy);
    if (hullMark.x > 0.25 && hullMark.x < 0.75)
        hullMark.y = (gbufferModelViewInverse * vec4(hullView, 1.0)).y;
    gl_FragData[4] = vec4(hullMark, length(hullView), 1.0);
#endif
""", 1)
        changed[path] = text
    path = PROGRAM + "fsh"
    text = changed[path].replace("uniform sampler2D colortex22;",
                                 "uniform sampler2D colortex22;\nuniform sampler2D colortex23;\n"
                                 "#ifdef FPP_CLASSIC_SURFACE\n" + hides + "#endif\n")
    changed[path] = insert_after(text, r"bool isWater = MATERIALS > 0\.99;", """
#ifdef FPP_CLASSIC_SURFACE
    if (isWater && isEyeInWater == 0) {
        vec4 hull = texelFetch2D(colortex23, ivec2(gl_FragCoord.xy), 0);
        vec3 ray = mat3(gbufferModelViewInverse) * viewPos;
        if (fppHullHides(hull, length(viewPos), ray, ray.y + gbufferModelViewInverse[3].y)) discard;
    }
#endif
""", count)


def wrap_volume(data):
    """One opposite-edge border per face for hosts that clamp 3D textures."""
    if len(data) != 256 * 256 * 16 * 2:
        raise ValueError("Expected a 256 x 256 x 16 RG8 foam volume")
    padded = bytearray()
    for z in range(-1, 17):
        for y in range(-1, 257):
            offset = ((z % 16) * 256 + y % 256) * 512
            row = data[offset:offset + 512]
            padded.extend(row[-2:] + row + row[:2])
    return bytes(padded)


def foam_controls(amount, opacity, jar):
    # Both v190b sliders cover [0, 2]. Imported settings can have float32 noise.
    values = []
    for name, value in (("amount", amount), ("opacity", opacity)):
        if type(value) not in (float, int) or not 0 <= value <= 2:
            raise ValueError("Expected foam " + name + " in [0, 2]")
        values.append(float(value))
    if not jar and values != [.8, .5]:
        raise ValueError("Custom foam settings need --foam-jar")
    return tuple(values)


def foam_options(parser):
    parser.add_argument("--foam-amount", type=float, default=.8, help="Foam amount from 0 to 2")
    parser.add_argument("--foam-opacity", type=float, default=.5, help="Foam opacity from 0 to 2")


def add_foam(src, changed, count, jar, amount=.8, opacity=.5):
    volume = "assets/physicsmod/textures/ocean/foam.dat"
    target = "shaders/texture/fpp-foam.dat"
    properties = "shaders/shaders.properties"
    if target in src.namelist() or "fppNoise" in changed[properties]:
        raise ValueError("Foam binding already used")
    with ZipFile(jar) as archive:
        if archive.namelist().count(volume) != 1 or archive.getinfo(volume).file_size != 2097152:
            raise ValueError("Expected the v190b Classic foam volume")
        data = archive.read(volume)
        if sha256(data).hexdigest() != "97bc56a286b6d84e3b8bd20b1c5326915d8da397fac412b03fff36d3455cef59":
            raise ValueError("Unexpected foam data")
    changed[target] = wrap_volume(data)
    changed[properties] += ("\ntexture.gbuffers.fppNoise = texture/fpp-foam.dat "
                            "TEXTURE_3D RG8 258 258 18 RG UNSIGNED_BYTE\n")
    helper = (ROOT / "shaders/foam.glsl").read_text(encoding="utf-8")
    helper = "#define FPP_PADDED_FOAM\n" + helper.replace("textureLod(", "texture3DLod(")
    for stage in ("vsh", "fsh"):
        entry = ENTRY + stage
        changed[entry] = insert_after(changed[entry], "#define FPP_CLASSIC_SURFACE", "\n#define FPP_FOAM", 1)
        text = changed[PROGRAM + stage]
        code = "varying vec3 fppLight;\n"
        if stage == "vsh":
            code += "uniform sampler2D lightmap;\n"
            text = insert_after(text, r"lmtexcoord.zw = lmcoord;", """
#ifdef FPP_FOAM
    fppLight = texture2DLod(lightmap, clamp(lmcoord, 0.0, 1.0), 0.0).rgb;
#endif
""", count)
        else:
            anchor = "frameTimeCounter, vec2(0.8, 0.5), 1.0)"
            if text.count(anchor) != count:
                raise ValueError("Unexpected Classic foam controls")
            text = text.replace(anchor, f"frameTimeCounter, vec2({amount}, {opacity}), 1.0)")
            code += "uniform sampler3D fppNoise;\n" + helper
            text = insert_after(text, r"void main\(\)\s*\{", "\n#ifdef FPP_FOAM\n    float fppCoverage = 0.0;\n#endif\n", 1)
            text = insert_after(text, r"gl_FragData\[3\]\.a = clamp\(lightmap.y,0.0,1.0\);", """
#ifdef FPP_FOAM
    if (fppCoverage > 0.0)
        fppApplyClassicFoam(gl_FragData[0], gl_FragData[1], fppLight, fppCoverage);
#endif
""", count)
        changed[PROGRAM + stage] = text.replace("void main()", "#ifdef FPP_FOAM\n" + code + "\n#endif\nvoid main()")


def export(input_path, output_path, origin=(0, 0), detail=1.0, probe=False, depth=False, hull=False, foam_jar=None,
           foam_amount=.8, foam_opacity=.5):
    controls = foam_controls(foam_amount, foam_opacity, foam_jar)
    if output_path.exists() or output_path.resolve() == input_path.resolve():
        raise FileExistsError("Choose an unused destination. Existing packs are preserved.")
    if not 0 <= detail <= 1:
        raise ValueError("Detail must be in [0,1]")
    if len(origin) != 2 or any(abs(c) > 30000000 for c in origin):
        raise ValueError("Choose an origin within the world")
    kernel = (ROOT / "shaders/classic_ocean.glsl").read_text(encoding="utf-8")
    defines = f"""
#define {TAG}
#define FPP_HEIGHT 1.0
#define FPP_SPEED 1.0
#define FPP_HORIZONTAL 1.0
#define FPP_DETAIL {13 + int(detail * 35)}
#define FPP_ORIGIN vec2({origin[0]}.0, {origin[1]}.0)
"""
    if depth:
        defines += "#define FPP_DEPTH\n"
    with ZipFile(input_path) as src:
        paths = src.namelist()
        if len(set(paths)) != len(paths):
            raise ValueError("Ambiguous archive members")
        count = 2 if "shaders/include/horizon/bliss_water.glsl" in paths else 1
        properties = "shaders/shaders.properties"
        stage_path = "shaders/world0/deferred4."
        if any(n.startswith(stage_path) for n in paths) or any(
            b"colortex22" in src.read(n) for n in paths
            if n.endswith((".vsh", ".fsh", ".glsl", ".csh", ".properties"))
        ):
            raise ValueError("The clock pass would conflict with an existing shader resource")
        changed = {
            properties: src.read(properties).decode("utf-8") + "\nsize.buffer.colortex22 = 2 1\n",
            stage_path + "fsh": (ROOT / "shaders/ocean_clock.fsh").read_text(encoding="utf-8"),
            stage_path + "vsh": """#version 400 compatibility
void main() {
    gl_Position = vec4(2.0 * gl_Vertex.xy - vec2(1.0), 0.0, 1.0);
}
""",
        }
        if probe:
            final = "shaders/dimensions/final.fsh"
            changed[final] = diagnostic(src.read(final).decode("utf-8"), kernel, defines)
        for stage in ("vsh", "fsh"):
            entry = src.read(ENTRY + stage).decode("utf-8")
            if TAG in entry or f'#include "/dimensions/all_translucent.{stage}"' not in entry:
                raise ValueError("Expected an unmodified Bliss water program")
            changed[ENTRY + stage] = insert_after(entry, r"#define OVERWORLD_SHADER", defines, 1)
            changed[PROGRAM + stage] = adapt(src.read(PROGRAM + stage).decode("utf-8"), stage, count, kernel)
        if hull:
            add_hull_mask(src, changed, count)
        if foam_jar:
            add_foam(src, changed, count, foam_jar, *controls)
        with ZipFile(output_path, "x", compression=ZIP_DEFLATED) as dst:
            if depth:
                dst.comment = struct.pack("<ii", *origin) + b"fABsPhysicsPro/Bliss-depth-v2"
            for name in paths:
                dst.writestr(name, changed[name] if name in changed else src.read(name))
            for name in changed.keys() - set(paths):
                dst.writestr(name, changed[name])
    return changed.keys()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0, 0))
    parser.add_argument("--detail", type=float, default=1.0)
    parser.add_argument("--probe", action="store_true", help="Instrument the final pass for a local QA capture")
    parser.add_argument("--depth", action="store_true", help="Read the native QA surface depth channel")
    parser.add_argument("--hull", action="store_true", help="Use an entity mask for nearby boat interiors")
    parser.add_argument("--foam-jar", type=Path, help="Private testing with a supplied v190b Classic foam volume")
    foam_options(parser)
    args = parser.parse_args()
    print(*export(args.source, args.destination, args.origin, args.detail, args.probe, args.depth,
                  args.hull, args.foam_jar, args.foam_amount, args.foam_opacity), sep="\n")
