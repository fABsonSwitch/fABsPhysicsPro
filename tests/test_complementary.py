"""Exercise the two privately supplied Complementary packs without installing them."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from test_photon import expand
import export_complementary as ec
import shader_profile


def reject(source, target, error=ValueError, **options):
    try:
        ec.export(source, target, **options)
    except error:
        return
    raise AssertionError("Unsupported pack or settings accepted")


def check(path, gpu):
    previous = sha256(path.read_bytes()).digest()
    origin = (-608, 3552)
    with TemporaryDirectory() as directory, ZipFile(path) as src:
        root = Path(directory)
        dest = root / "adapted.zip"
        original, digest = shader_profile._read(src)
        profile = ec.PROFILES[digest]
        assert "block.32000=water flowing_water" in original["shaders/block.properties"]
        info = shader_profile.inspect_pack(path)
        assert info["family"] == profile and info["java_api_calls"]
        assert info["exporter_candidate"] == "export_complementary.py"
        ec.export(path, dest, origin=origin)
        result = shader_profile.inspect_pack(dest)
        assert result["family"] == "complementary-adapted-layout" and not result["issues"], result
        assert result["export_tag"] == "classic" and result["exporter_candidate"] is None
        with ZipFile(dest) as z:
            assert z.testzip() is None
            assert z.comment == (b"FPP-complementary" + struct.pack("<ii", *origin)
                                 + b"fABsPhysicsPro/Bliss-depth-v2")
            assert {n for n in src.namelist() if src.read(n) != z.read(n)} == {
                ec.ENTRY+"vsh", ec.ENTRY+"fsh", ec.PROPERTIES}
            assert set(z.namelist()) - set(src.namelist()) == {ec.PRIVATE, ec.CLOCK+"vsh", ec.CLOCK+"fsh"}
            assert z.read(ec.PROPERTIES).count(b"size.buffer.colortex22 = 2 1") == 1
            body = z.read(ec.PRIVATE).decode()
            assert "if (!fppMarked) DoWave(position.xyz, mat);" in body
            assert "if (mat != 32000) return result;" in body
            assert "int(mc_Entity.x + 0.5) != 32000" in body
            assert "glVertexM = physics_oceanVertex(gl_Vertex);" in body
            assert "PhysicsOceanData ocean = physics_oceanFragment();" in body
            assert "vec3(slope.x, 0.6, slope.z)" in body
            assert "PhysicsOceanData(vec3(0.0, 1.0, 0.0), 0.0)" in body
            for suffix in ("vsh", "fsh"):
                stage = expand(z, ec.ENTRY+suffix)
                assert stage.count("uniform sampler2D colortex22;") == 1
                assert "#define PHYSICS_OCEAN_V3" in stage
                assert "#define FPP_DETAIL 48" in stage
                assert "#define FPP_ORIGIN vec2(-608.0, 3552.0)" in stage
                (root/("clock."+suffix)).write_bytes(z.read(ec.CLOCK+suffix))
            if gpu:
                for iris in ("", "#define IS_IRIS\n"):
                    defines = iris + "#define MC_VERSION 260400\n#define MC_HAND_DEPTH 0.125\n#define MC_SHADOW_QUALITY 1.0\n"
                    for suffix in ("vsh", "fsh"):
                        stage = expand(z, ec.ENTRY+suffix).replace("\n", "\n"+defines, 1)
                        (root/("water."+suffix)).write_text(stage, encoding="utf-8")
                    subprocess.run([gpu.resolve(), root, "--water"], check=True)
        reject(path, path, FileExistsError)
        refused = root/"refused.zip"
        reject(dest, refused)
        reject(path, refused, detail=float("nan"))
        reject(path, refused, origin=(True, 0))
        reject(path, refused, origin=(0, -30000001))
        altered = root / path.name
        with ZipFile(altered, "x") as z:
            for name in src.namelist():
                z.writestr(name, src.read(name) + (b"\n// local change" if name == ec.PROGRAM else b""))
        reject(altered, refused)
        assert not refused.exists()
        minimal = root/"low.zip"
        ec.export(path, minimal, detail=0)
        with ZipFile(minimal) as z:
            assert b"#define FPP_DETAIL 13" in z.read(ec.ENTRY+"fsh")
    assert sha256(path.read_bytes()).digest() == previous
    print(profile, "passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="+")
    parser.add_argument("--gpu", type=Path)
    args = parser.parse_args()
    for path in args.source:
        check(path, args.gpu)
