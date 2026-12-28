"""Check staged 3LR fire exports against the pre-fire archives."""
import argparse
import re
import sys
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import export_fire as fire


def check(source, destination):
    with ZipFile(source) as before:
        changes = fire.updated(before)
        if source.name.startswith("Bliss_"):
            assert not changes
            assert not destination.exists() or source.read_bytes() == destination.read_bytes()
            return 0
        assert changes
        with ZipFile(destination) as pack:
            assert pack.testzip() is None
            assert pack.comment == before.comment
            assert pack.namelist() == before.namelist()
            assert not fire.updated(pack), "Repeated export should be a no-op"
            for a, b in zip(before.infolist(), pack.infolist()):
                for attr in ("date_time", "extra", "comment", "external_attr", "compress_type",
                             "flag_bits", "create_system"):
                    assert getattr(a, attr) == getattr(b, attr), (a.filename, attr)
                key = a.filename
                assert pack.read(key) == (changes[key] if key in changes else before.read(a)), key
                if key in changes:
                    assert re.fullmatch(r"shaders/(?:shaders\.properties|(?:world0/)?"
                                        r"(?:gbuffers_(?:particles(?:_translucent)?|textured(?:_lit)?)"
                                        r"|composite(?:[126]|15)?)\.[fv]sh)", key), key

            props = pack.read(fire.PROPERTIES)
            fragments = [k for k in changes if k.endswith(".fsh")]
            spook = source.name.startswith("Spooklementary_")
            target = b"colortex10" if spook else b"colortex23"
            if spook:
                assert "shaders/world0/composite6.fsh" in changes
                assert "shaders/world0/final.fsh" not in changes
            for path in fragments:
                data = pack.read(path)
                assert b"gl_FragDepth =" not in data
                if "/gbuffers_" in path:
                    if source.name.startswith("Derivative_"):
                        assert b"colortex23Format = RGBA8;" in data
                        assert b"fppSprite = vec4(fppColor, fppFrontAlpha);" in data
                        if path.endswith("particles_translucent.fsh"):
                            assert b"sceneColor.a = (alpha - fppFrontAlpha)" in data
                            assert b"if (isEyeInWater != 0) fppFrontAlpha = 0.0;" in data
                            assert b"fppColor = texel.rgb * fppSpriteTint" in data
                    elif spook:
                        assert b"colortex10Format = RGBA8;" in data
                    else:
                        assert b"colortex23Format = R8;" in data
                    assert target + b"Clear = true;" in data
                    assert b"ivec2(256,288)" in data and b"ivec2(128,128)" in data
                    assert b"smoothstep(16.0, 48.0," in data
                    if spook:
                        assert b"RENDERTARGETS: 0,6,3,10" in data
                        assert b"fppFire = textureSize(tex, 0) == ivec2(256,288)" in data
                        assert data.index(b"vec4 fppSprite =") < data.index(b"DoLighting(color,")
                        assert b"color.a = fppSprite.a;" in data
                        assert b"gl_FragData[0] = color;" in data
                        assert b"color.a = (clamp(color.a" not in data
                        assert b"gl_FragData[3] = vec4(fppFire ? fppSprite.rgb" in data
                    else:
                        assert re.search(rb"RENDERTARGETS:\s*[\d,]+,23\s*\*/", data)
                    name = Path(path).stem.encode()
                    assert b"blend." + name + b"." + target + b"=SRC_ALPHA ONE_MINUS_SRC_ALPHA" in props
                elif path.endswith("/composite6.fsh"):
                    assert spook
                    assert b"uniform sampler2D colortex10;" in data
                    assert b"isEyeInWater == 0" in data
                    assert b"texelFetch(colortex10, texelCoord, 0)" in data
                    front = data.index(b"color = max(color, color * (1.0 - fppFront.a) + fppFront.rgb);")
                    assert data.index(b"DoTAA(color, temp, z1);") < front
                    assert front < data.index(b"gl_FragData[0] = vec4(color, 1.0);")
                else:
                    assert b"uniform sampler2D " + target + b";" in data
                    assert b"isEyeInWater == 0" in data
                    if source.name.startswith("Derivative_"):
                        assert path.endswith("/composite15.fsh")
                        front = data.index(b"+ fppFront.rgb;")
                        assert data.index(b"CalculateBloomFog(color, texel);") < front
                        assert front < data.index(b"color = TONEMAP(color);")
                    elif source.name.startswith("Photon"):
                        assert b"translucent_color - fppFront" in data
                        assert data.index(b"+ fppFront.rgb;") > data.index(b"+ fog_scattering;")
                    else:
                        assert b"fppBeforeVolume" in data
            if source.name.startswith("MakeUp_") and "shaders/deferred4.fsh" in pack.namelist():
                for ext in ("fsh", "vsh"):
                    name = "gbuffers_textured." + ext
                    assert pack.read("shaders/" + name) == pack.read("shaders/world0/" + name)
                assert "shaders/composite.fsh" in changes
            return len(fragments)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    originals = sorted(args.source.glob("*_3LR_Physics_Pro.zip")) if args.source.is_dir() else [args.source]
    if not originals:
        raise ValueError("No shader archives")
    for original in originals:
        count = check(original, args.output / original.name)
        print(original.name, "passed,", count, "changed programs")
