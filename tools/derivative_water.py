"""Composite Physics Pro crests and rain rings in Derivative 26.5's water pass."""

from pathlib import Path
from zipfile import ZipFile
import argparse


WATER = "shaders/program/Gbuffers/fpp_fsh.glsl"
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


def patch_archive(source: Path, target: Path) -> None:
    with ZipFile(source) as src:
        if b'fpp_fsh.glsl' not in src.read("shaders/world0/gbuffers_water.fsh"):
            raise ValueError("Expected the Physics Pro overworld adapter")
        fragment = patch_fragment(src.read(WATER).decode()).encode()
        with ZipFile(target, 'x') as dst:
            dst.comment = src.comment
            for entry in src.infolist():
                data = fragment if entry.filename == WATER else src.read(entry)
                dst.writestr(entry.filename, data, compress_type=entry.compress_type)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('target', type=Path)
    args = parser.parse_args()
    patch_archive(args.source, args.target)
