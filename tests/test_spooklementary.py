"""Private Spooklementary regression and shared GPU checks for the two local adapters."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import export_spooklementary as es
import shader_profile
from test_photon import expand


def rejected(module, src, dst, error=ValueError, **options):
    try:
        module.export(src, dst, **options)
    except error:
        return
    raise AssertionError("Accepted unsupported input")


def check_pack(path, gpu, module, prefix, entries, validate, variants):
    original = sha256(path.read_bytes()).digest()
    origin = (-608, 3552)
    with TemporaryDirectory() as directory, ZipFile(path) as src:
        base = Path(directory)
        dest = base/"waves.zip"
        texts, digest = shader_profile._read(src)
        profile = module.PROFILES[digest]
        module.export(path, dest, origin=origin)
        with ZipFile(dest) as z:
            assert z.testzip() is None
            assert z.comment == prefix + struct.pack("<ii", *origin) + b"fABsPhysicsPro/Bliss-depth-v2"
            assert {n for n in src.namelist() if src.read(n) != z.read(n)} == {
                es.ENTRY+"vsh", es.ENTRY+"fsh", es.PROPERTIES}
            assert set(z.namelist()) - set(src.namelist()) == entries | {es.CLOCK+"vsh", es.CLOCK+"fsh"}
            assert z.read(es.PROPERTIES).count(b"size.buffer.colortex22 = 2 1") == 1
            validate(texts, z)
            stages = {}
            for ext in ("vsh", "fsh"):
                body = expand(z, es.ENTRY+ext)
                assert body.count("uniform sampler2D colortex22;") == 1
                assert "#define FPP_DETAIL 48" in body
                assert "#define FPP_ORIGIN vec2(-608.0, 3552.0)" in body
                stages[ext] = body
                (base/("clock."+ext)).write_bytes(z.read(es.CLOCK+ext))
            if gpu:
                for variant in ({}, *variants):
                    for ext, text in stages.items():
                        defines = "#define MC_VERSION 260400\n#define MC_HAND_DEPTH 0.125\n#define MC_SHADOW_QUALITY 1.0\n"
                        if variant:
                            defines += "#define IS_IRIS\n"
                        for old, new in variant.items():
                            assert old in text, old
                            text = text.replace(old, new)
                        (base/("water."+ext)).write_text(text.replace("\n", "\n"+defines, 1), encoding="utf-8")
                    subprocess.run([gpu.resolve(), base, "--water"], check=True)
        lower = base/"low.zip"
        module.export(path, lower, detail=0.0)
        with ZipFile(lower) as z:
            assert b"#define FPP_DETAIL 13" in z.read(es.ENTRY+"fsh")
        rejected(module, path, path, FileExistsError)
        refused = base/"refused.zip"
        rejected(module, dest, refused)
        rejected(module, path, refused, detail=float("nan"))
        rejected(module, path, refused, detail=1.1)
        rejected(module, path, refused, origin=(0, 30000001))
        # Keep both the genuine file name and all original markers.
        altered = base/path.name
        with ZipFile(altered, "x") as z:
            for name in src.namelist():
                z.writestr(name, src.read(name) + (b"\n// edit" if name == es.ENTRY+"vsh" else b""))
        before = sha256(altered.read_bytes()).digest()
        rejected(module, altered, refused)
        assert sha256(altered.read_bytes()).digest() == before and not refused.exists()
    assert sha256(path.read_bytes()).digest() == original
    print(profile, "passed")


def validate(texts, z):
    assert "block.32000=water flowing_water" in texts["shaders/block.properties"]
    main = z.read(es.PRIVATE).decode()
    assert main.count("position.y += fppOpenWater(") == 1
    assert "if (!fppMarked) DoWave(position.xyz, mat);" in main
    assert es.include(es.PRIVATE_IPBR) in main
    assert es.include(es.PRIVATE_WATER) in main and es.include(es.PRIVATE_WATER) in z.read(es.PRIVATE_IPBR).decode()
    material = z.read(es.PRIVATE_WATER).decode()
    assert material.count("fppOpenWater(") == 1
    assert "mat == 32000 && fppDepth > 0.0 && abs(NdotU) > 0.9995" in material
    assert material.index("if (fppSurface)") < material.index("noGeneratedNormals = true;\n    } else {")
    assert material.index("noGeneratedNormals = true;\n    } else {") < material.index("vec2 parallaxMult")
    assert "lightNormal = fppSurface ? normalM" in material


def arguments(description):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("source", type=Path)
    parser.add_argument("--gpu", type=Path)
    return parser.parse_args()


if __name__ == "__main__":
    args = arguments(__doc__)
    check_pack(args.source, args.gpu, es, b"FPP-spooklementary",
               {es.PRIVATE, es.PRIVATE_IPBR, es.PRIVATE_WATER}, validate, [
                   {"#define RP_MODE 1": "#define RP_MODE 0", "#define WATER_STYLE_DEFINE -1": "#define WATER_STYLE_DEFINE 1"},
                   {"#define RP_MODE 1": "#define RP_MODE 2", "#define WATER_STYLE_DEFINE -1": "#define WATER_STYLE_DEFINE 2"},
               ])
