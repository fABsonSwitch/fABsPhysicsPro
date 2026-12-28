"""Keep nearby Bedrock particle sprites in front of distant fog in 3LR packs.

Post-process the final Physics Pro archives, after terrain and ripple injection.
Only overworld entry points are specialized. Leave shared sources alone so that
other dimensions and native shader options keep their original outputs.
"""
from __future__ import annotations

import argparse
import copy
import re
import zipfile
from pathlib import Path

MASK = """
/*
const int colortex23Format = R8;
const bool colortex23Clear = true;
const vec4 colortex23ClearColor = vec4(0.0, 0.0, 0.0, 0.0);
*/
float fppSpriteWeight(ivec2 atlas, float distanceToEye) {
    bool nearAtlas = atlas == ivec2(256,288) || atlas == ivec2(128,128);
    return nearAtlas ? 1.0 - smoothstep(16.0, 48.0, distanceToEye) : 0.0;
}
"""

READ = """
uniform sampler2D colortex23;
"""
PROPERTIES = "shaders/shaders.properties"


def once(text, anchor, replacement):
    if text.count(anchor) != 1:
        raise ValueError(f"Unexpected shader layout around {anchor!r}")
    return text.replace(anchor, replacement)


def before_end(text, suffix):
    i = text.rindex("}")
    return text[:i] + "    " + suffix + "\n" + text[i:]


def specialize(z, path, program):
    """Expand only the selected entry point's top-level absolute include."""
    text = z.read(path).decode().replace("\r\n", "\n")
    if program:
        body = z.read("shaders/" + program).decode().replace("\r\n", "\n")
        if re.search(r'(?m)^\s*#include\s+"[^/]', body):
            raise ValueError(f"Relative include in {program}")
        text = once(text, f'#include "/{program}"', body)
    return text


def targets(old, index, alpha):
    return (f'/* RENDERTARGETS: {",".join(old)},23 */\n'
            f'    gl_FragData[{index}] = vec4(fppCoverage, 0.0, 0.0, clamp({alpha},0.0,1.0));')


def particles(text, family, stage):
    # Coverage is accumulated by source-over blending, after the original
    # discard and depth tests. A zero-weight sprite attenuates layers behind it.
    if family == "MakeUp":
        text = once(text, "#version 120", "#version 430 compatibility")
    text = text.replace("void main()", MASK + "void main()", 1)
    if family in ("Complementary", "Spooklementary"):
        anchor = "float lViewPos = length(viewPos);"
        text = once(text, anchor, anchor + """
    float fppCoverage = fppSpriteWeight(textureSize(tex, 0), lViewPos);""")
        text = once(text, "if (cloudLinearDepth > 0.0)",
                    "if (cloudLinearDepth > 0.0 && (fppCoverage == 0.0 || isEyeInWater != 0))")
        if family == "Complementary":
            text = once(text, "/* DRAWBUFFERS:063 */", "")
            text = once(text, "/* DRAWBUFFERS:0634 */", targets("0634", 4, "color.a"))
            anchor = "gl_FragData[3] = vec4(0.0, 1.0, 0.0, 1.0);"
            return once(text, anchor, anchor + "\n    #else\n        " + targets("063", 3, "color.a"))
        # Spook keeps the native sprite in the scene. Its auxiliary texture
        # holds the fire color and the combined smoke/fire coverage in alpha.
        text = text.replace("colortex23", "colortex10").replace("colortex10Format = R8;", "colortex10Format = RGBA8;")
        text = once(text, "vec3 playerPos = ViewToPlayer(viewPos);", """bool fppFire = textureSize(tex, 0) == ivec2(256,288) && fppCoverage > 0.0 && isEyeInWater == 0;
    vec4 fppSprite = color;
    vec3 playerPos = ViewToPlayer(viewPos);""")
        text = once(text, "if (atlasSize.x < atlasCheck)", "if (!fppFire && atlasSize.x < atlasCheck)")
        text = once(text, "if (lViewPos - 1.0 < dither)", "if (!fppFire && lViewPos - 1.0 < dither)")
        text = once(text, "vec3 translucentMult = mix(", """if (fppFire) {
        color.rgb = mix(color.rgb, fppSprite.rgb, fppCoverage);
        color.a = fppSprite.a;
    }
    vec3 translucentMult = mix(""")
        return once(text, "/* DRAWBUFFERS:063 */", """/* RENDERTARGETS: 0,6,3,10 */
    gl_FragData[3] = vec4(fppFire ? fppSprite.rgb : vec3(0.0), fppCoverage * clamp(color.a,0.0,1.0));""")
    if family == "Solas":
        return once(text, "/* DRAWBUFFERS:01 */",
                    "float fppCoverage = fppSpriteWeight(textureSize(gtexture, 0), length(viewPos));\n    "
                    + targets("01", 2, "albedo.a"))
    if family == "Photon":
        text = once(text, "/* RENDERTARGETS: 13 */", """/* RENDERTARGETS: 13,23 */
layout(location = 1) out vec4 fppFireMask;""")
        return before_end(text, """fppFireMask = vec4(fppSpriteWeight(textureSize(gtexture, 0), length(position_scene)),
                       0.0, 0.0, clamp(fragment_color.a, 0.0, 1.0));""")
    # MakeUp and Derivative have no common fragment position varying.
    text = once(text, MASK, "varying vec3 fppSpriteView;\n" + MASK)
    if family == "MakeUp":
        return once(text, '#include "/src/writebuffers.glsl"', """
    blockColor = clamp(blockColor, vec4(0.0), vec4(vec3(50.0), 1.0));
    gl_FragData[0] = blockColor;
    gl_FragData[1] = vec4(1.0);
    float fppCoverage = fppSpriteWeight(textureSize(tex, 0), length(fppSpriteView));
    """ + targets("12", 2, "blockColor.a"))
    # Derivative applies water absorption before composite1, then reprojects
    # with the *background* velocity. A mask over its fog pass cannot undo
    # either operation. Store the actual sprite in the same attachment.
    text = once(text, "colortex23Format = R8;", "colortex23Format = RGBA8;")
    translucent = stage == "gbuffers_particles_translucent"
    old = "4" if translucent else "673"
    text = once(text, f"/* DRAWBUFFERS:{old} */",
                f"/* RENDERTARGETS: {','.join(old)},23 */\nlayout(location = {len(old)}) out vec4 fppSprite;")
    if stage.startswith("gbuffers_particles"):
        # The blue splash heuristic must not desaturate soul flames.
        text = once(text, "float luminance = dot(albedo,", """if (textureSize(tex, 0) == ivec2(256,288)) splashMask = 0.0;
    float luminance = dot(albedo,""")
    alpha = {"gbuffers_textured_lit": "albedo.a", "gbuffers_particles": "outputAlpha"}.get(stage, "alpha")
    suffix = f"""ivec2 fppAtlas = textureSize(tex, 0);
    float fppFrontAlpha = fppSpriteWeight(fppAtlas, length(fppSpriteView)) * clamp({alpha}, 0.0, 1.0);
    vec3 fppColor = albedo.rgb;"""
    if translucent:
        text = once(text, "varying vec3 fppSpriteView;", "varying vec3 fppSpriteView, fppSpriteTint;")
        suffix += """
    if (isEyeInWater != 0) fppFrontAlpha = 0.0;
    if (fppAtlas == ivec2(256,288)) fppColor = texel.rgb * fppSpriteTint;
    // Keep the uncovered fraction in sceneColor. Source-over composition of
    // the two layers recovers the original alpha, including at 16..48 m.
    sceneColor.a = (alpha - fppFrontAlpha) / max(1.0 - fppFrontAlpha, 0.00001);"""
    return before_end(text, suffix + """
    fppSprite = vec4(fppColor, fppFrontAlpha);""")


def composite(text, family):
    text = text.replace("void main()", READ + "void main()", 1)
    if family == "Derivative":
        # composite15 first resolves bloomy fog and the wet weather wash.
        # Rejoin before exposure and tone mapping, with native opaque depth
        # already tested during the particle draw.
        anchor = "#ifdef PURKINJE_SHIFT\n\t\tcolor = PurkinjeShift(color);"
        return once(text, anchor, """if (isEyeInWater == 0) {
        vec4 fppFront = texelFetch(colortex23, texel, 0);
        color = color * (1.0 - fppFront.a) + fppFront.rgb;
    }
    """ + anchor)
    read = "texelFetch(colortex23, ivec2(gl_FragCoord.xy), 0).r"
    if family == "Spooklementary":
        text = text.replace("colortex23", "colortex10")
        read = "texelFetch(colortex10, ivec2(gl_FragCoord.xy), 0).a"
    if family == "Photon":
        # Photon, like Bliss, retains premultiplied transparency separately.
        anchor = "vec4 translucent_color = texelFetch(colortex13, texel, 0);"
        text = once(text, anchor, anchor + f"""
    vec4 fppFront = vec4(0.0);
    if (isEyeInWater == 0 && translucent_color.a > 0.00001) {{
        float a = min({read}, translucent_color.a);
        fppFront = vec4(translucent_color.rgb * (a / translucent_color.a), a);
        translucent_color = (translucent_color - fppFront) / max(1.0 - a, 0.00001);
    }}""")
        return before_end(text, "fragment_color = fragment_color * (1.0 - fppFront.a) + fppFront.rgb;")
    # The other families store particles already blended into scene RGB.
    # Retain their pre-volume color in the pack's native working space.
    target, original = "color", "fppBeforeVolume"
    if family == "MakeUp":
        read = "texture2DLod(colortex23, texcoord, 0).r"
        start = "vec4 blockColor = texture2DLod(colortex1, texcoord, 0);"
        stop = "// Bloom source"
        target = "blockColor.rgb"
    elif family == "Solas":
        start = "vec3 color = texture2D(colortex0, texCoord).rgb;"
        stop = "gl_FragData[0].rgb = color;"
    else:
        start = "vec3 color = texelFetch(colortex0, texelCoord, 0).rgb;"
        stop = "gl_FragData[0] = vec4(color, 1.0);"
        original = "pow(max(fppBeforeVolume, vec3(0.0)), vec3(2.2))"
    text = once(text, start, start + f"\n    vec3 fppBeforeVolume = {target};")
    restore = f"if (isEyeInWater == 0) {target} = mix({target}, {original}, {read});"
    if family == "MakeUp":
        anchor = "    #ifdef BLOOM\n        // Bloom source"
        return once(text, anchor, "    " + restore + "\n" + anchor)
    return once(text, stop, restore + "\n    " + stop)


FAMILIES = {
    "Complementary": ("program/gbuffers_textured.glsl", "composite1", "program/composite1.glsl"),
    "Spooklementary": ("program/gbuffers_textured.glsl", "composite1", "program/composite1.glsl"),
    "Solas": ("programs/gbuffers_textured.glsl", "composite1", "programs/composite1.glsl"),
    "Derivative": ("program/Gbuffers/Textured.frag", "composite15", "program/Post/Grade.glsl"),
    "MakeUp": ("common/solid_blocks_fragment.glsl", "composite", "common/composite_fragment.glsl"),
    "Photon": ("program/gbuffers_all_translucent.fsh", "composite2", "program/c1_blend_layers.fsh"),
}


def updated(z: zipfile.ZipFile) -> dict[str, bytes]:
    """Return only changed archive entries. Reject incompatible layouts."""
    if "shaders/dimensions/fpp_debris_particles.fsh" in z.namelist():
        if (b"fppNear" in z.read("shaders/dimensions/fpp_debris_particles.fsh")
                and b"fppFront.rgb" in z.read("shaders/dimensions/composite3.fsh")):
            return {}
        raise ValueError("Apply export_particle_fog.py to Bliss first")
    family = Path(z.filename).name.split("_")[0]
    program, composite_stage, composite_program = FAMILIES[family]
    base = "shaders/" if family == "Solas" else "shaders/world0/"
    props = z.read(PROPERTIES)
    attachment = 10 if family == "Spooklementary" else 23
    if b"fppSpriteWeight" in z.read(base + "gbuffers_textured.fsh"):
        if family == "Spooklementary" and b"fppFront.rgb" not in z.read(base + "composite6.fsh"):
            raise ValueError("Use the pre-fire Spooklementary archive for late compositing")
        if family == "Derivative" and b"fppFront.rgb" not in z.read(base + "composite15.fsh"):
            raise ValueError("Use the pre-fire Derivative archive for late compositing")
        return {}
    for k in z.namelist():
        if k.endswith((".fsh", ".vsh", ".glsl", ".inc", ".frag", ".properties")):
            if re.search(rb"\bcolortex23|RENDERTARGETS:[\d, ]*\b23\b", z.read(k)):
                raise ValueError(f"Occupied attachment 23 in {k}")
            if family == "Spooklementary" and re.search(rb"\bcolortex10|RENDERTARGETS:[\d, ]*\b10\b", z.read(k)):
                raise ValueError(f"Occupied attachment 10 in {k}")
    stages = {"gbuffers_textured": program}
    if family == "Derivative":
        stages.update(gbuffers_particles="program/Gbuffers/Particles.frag",
                      gbuffers_particles_translucent="program/Gbuffers/ParticlesTranslucent.frag",
                      gbuffers_textured_lit="program/Gbuffers/TexturedLit.frag")
    if family == "Photon":
        stages["gbuffers_particles_translucent"] = program
    result = {}
    for stage, entry in stages.items():
        path = base + stage + ".fsh"
        result[path] = particles(specialize(z, path, entry), family, stage).encode()
        if family in ("Derivative", "MakeUp"):
            vp = base + stage + ".vsh"
            vertex = once(z.read(vp).decode(), "#undef main", "#undef main\nvarying vec3 fppSpriteView;")
            if stage == "gbuffers_particles_translucent":
                vertex = once(vertex, "varying vec3 fppSpriteView;", "varying vec3 fppSpriteView, fppSpriteTint;")
                vertex = once(vertex, "fppOriginalMain();", "fppOriginalMain();\n    fppSpriteTint = gl_Color.rgb;")
            result[vp] = once(vertex, "fppOriginalMain();",
                              "fppOriginalMain();\n    fppSpriteView = (gl_ModelViewMatrix * gl_Vertex).xyz;").encode()
        props += f"\nblend.{stage}.colortex{attachment}=SRC_ALPHA ONE_MINUS_SRC_ALPHA ONE ONE_MINUS_SRC_ALPHA\n".encode()
    path = base + composite_stage + ".fsh"
    result[path] = composite(specialize(z, path, composite_program), family).encode()
    if family == "Spooklementary":
        # composite7 is disabled without FXAA. composite6 always runs and
        # outputs the post-TAA scene. Recovery can only brighten this result.
        path = base + "composite6.fsh"
        text = specialize(z, path, "program/composite6.glsl")
        text = text.replace("void main()", "uniform sampler2D colortex10;\nvoid main()", 1)
        anchor = "/* DRAWBUFFERS:32 */"
        result[path] = once(text, anchor, """if (isEyeInWater == 0) {
        vec4 fppFront = texelFetch(colortex10, texelCoord, 0);
        color = max(color, color * (1.0 - fppFront.a) + fppFront.rgb);
    }
    """ + anchor).encode()
    if family == "MakeUp" and "shaders/deferred4.fsh" in z.namelist():
        # The optional Arke fallback mirrors the overworld receivers in the
        # root. Keep that pairing without replacing the root composite options.
        for ext in ("fsh", "vsh"):
            name = "gbuffers_textured." + ext
            if z.read("shaders/" + name) != z.read(base + name):
                raise ValueError("Unpaired MakeUp particle receiver")
            result["shaders/" + name] = result[base + name]
        path = "shaders/composite.fsh"
        result[path] = composite(specialize(z, path, composite_program), family).encode()
    result[PROPERTIES] = props
    return result


def export(source: Path, destination: Path) -> bool:
    if source.resolve() == destination.resolve():
        raise ValueError("Use a separate staging directory")
    with zipfile.ZipFile(source) as z:
        changes = updated(z)
        if not changes:
            return False
        destination.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(destination, "w") as out:
            out.comment = z.comment
            for info in z.infolist():
                key = info.filename
                out.writestr(copy.copy(info), changes[key] if key in changes else z.read(info))
    return True


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    paths = sorted(args.source.glob("*.zip")) if args.source.is_dir() else [args.source]
    for path in paths:
        print(path.name, "updated" if export(path, args.output / path.name) else "already protected")
