"""Composite Physics Pro crests and rain rings in Derivative 26.5's water pass."""

from pathlib import Path
from zipfile import ZipFile
import argparse


WATER = "shaders/program/Gbuffers/fpp_fsh.glsl"
FOG = "shaders/world0/composite1.fsh"
REFLECTION = "reflectionData = CalculateSpecularReflections(normalData, cube(lightmap.g), viewPos.xyz);"
COMPOSITE = """
    // Derivative reads transparent albedo for ice and glass only. Water
    // combines premultiplied reflected light with transmitted scene light.
    if (fppCoverage > 0.0) {
        vec3 sky = texelFetch(colortex5, ivec2(skyCaptureRes.x, 1), 0).rgb;
        vec3 sun = texelFetch(colortex5, ivec2(skyCaptureRes.x, 0), 0).rgb;
        vec3 foamLight = (sky + sun * max(0.0, dot(normalData, mat3(gbufferModelView) * worldSunVector)))
                         * cube(lightmap.g) + vec3(0.08, 0.06, 0.04) * cube(lightmap.r);
        // Fade both reflection and transmission by the same coverage.
        reflectionData = mix(reflectionData, vec4(max(foamLight, vec3(0.002)), 0.0), fppCoverage);
    }"""


def patch_fragment(source: str) -> str:
    changes = [
        ("vec3 fppMaterial(inout vec4 base)", "vec3 fppMaterial(out float coverage)"),
        ("float coverage=fppFftCoverage(", "coverage=fppFftCoverage("),
        ("    base=mix(base,vec4(1.0),coverage);", ""),
        ("vec3 normalData;", "vec3 normalData;\n    float fppCoverage = 0.0;"),
        ("fppMaterial(albedo)", "fppMaterial(fppCoverage)"),
        (REFLECTION, REFLECTION + COMPOSITE),
    ]
    for old, new in changes:
        if source.count(old) != 1:
            raise ValueError(f"Unexpected Derivative water source at {old!r}")
        source = source.replace(old, new)
    return source


def patch_fog(source: str) -> str:
    """Use native fog distance when 3LR has no valid horizon in this frame."""
    # A cleared horizon has radius zero. Dividing by it fogs out even the
    # first-person layer. Leave the valid 3LR range and both fog curves intact.
    changes = (
        ("#define far float(dhRenderDistance)",
         "float fppFogRange = hbActive() ? float(dhRenderDistance) : max(far, 1.0);\n"
         "\t\t#else\n\t\t\tfloat fppFogRange = max(far, 1.0);"),
        ("-fogDist / far * density", "-fogDist / fppFogRange * density"),
        ("eyeSkylightFix / far))", "eyeSkylightFix / fppFogRange))"),
    )
    if '#include "/include/horizon/bindings.glsl"' not in source:
        raise ValueError("Expected Derivative horizon bindings")
    for old, new in changes:
        if source.count(old) != 1:
            raise ValueError(f"Unexpected Derivative fog source at {old!r}")
        source = source.replace(old, new)
    return source


def patch_archive(source: Path, target: Path) -> None:
    with ZipFile(source) as src:
        if b'fpp_fsh.glsl' not in src.read("shaders/world0/gbuffers_water.fsh"):
            raise ValueError("Expected the Physics Pro overworld adapter")
        patches = {
            WATER: patch_fragment(src.read(WATER).decode()).encode(),
            FOG: patch_fog(src.read(FOG).decode()).encode(),
        }
        with ZipFile(target, 'x') as dst:
            dst.comment = src.comment
            for entry in src.infolist():
                data = patches[entry.filename] if entry.filename in patches else src.read(entry)
                dst.writestr(entry.filename, data, compress_type=entry.compress_type)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('target', type=Path)
    args = parser.parse_args()
    patch_archive(args.source, args.target)
