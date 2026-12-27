"""Local integration checks using privately installed Bliss and v190b archives."""
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from export_bliss import export, ENTRY, PROGRAM, foam_controls
import export_fft as fft
import export_ripples as ripples


def check(source, fabric, forge):
    with TemporaryDirectory() as tmp:
        signature = None
        for index, jar in enumerate((None, fabric, forge)):
            out = Path(tmp) / f"{index}.zip"
            export(source, out, depth=True, hull=True, foam_jar=jar)
            with ZipFile(out) as pack:
                assert not pack.testzip()
                assert len(set(pack.namelist())) == len(pack.namelist())
                assert pack.comment.endswith(b"fABsPhysicsPro/Bliss-depth-v2")
                assert b"entity.19782=bamboo_raft bamboo_chest_raft" in pack.read("shaders/entity.properties")
                assert b"fppHullHides(hull," in pack.read(PROGRAM+"fsh")
                assert b"fppHullTravel(lmtexcoord.xy" in pack.read(PROGRAM.replace("all_translucent","all_solid")+"fsh")
                for ext in ("vsh", "fsh"):
                    assert pack.read(ENTRY + ext).count(b"#define FPP_FOAM") == bool(jar)
                assert pack.read("shaders/shaders.properties").count(b"texture.gbuffers.fppNoise =") == bool(jar)
                assert pack.read(PROGRAM + "fsh").count(b"fppApplyClassicFoam(gl_FragData[0]") == (2 if jar else 0)
                assert ("shaders/texture/fpp-foam.dat" in pack.namelist()) == bool(jar)
                if jar:
                    padded = pack.read("shaders/texture/fpp-foam.dat")
                    assert len(padded) == 258 * 258 * 18 * 2
                    with ZipFile(jar) as original:
                        volume = original.read("assets/physicsmod/textures/ocean/foam.dat")
                    for z in range(18):
                        for y in range(258):
                            start = ((z-1) % 16 * 256 + (y-1) % 256) * 512
                            row = volume[start:start+512]
                            pos = (z*258+y)*516
                            assert padded[pos:pos+516] == row[-2:] + row + row[:2]
                    assert b"#define FPP_PADDED_FOAM" in pack.read(PROGRAM + "fsh")
                    current = {s.filename: (s.file_size, s.CRC) for s in pack.infolist()}
                    if signature is not None:
                        assert signature == current
                    signature = current
        for value in (-.01, 2.01, float("nan"), float("inf"), True):
            for pair in ((value, .5), (.8, value)):
                try:
                    foam_controls(*pair, fabric)
                except ValueError:
                    pass
                else:
                    raise AssertionError("Invalid foam range")
        for idx, writer in enumerate((export, ripples.export, fft.export)):
            path = Path(tmp) / f"controls{idx}.zip"
            writer(source, path, foam_jar=forge, foam_amount=2., foam_opacity=0.)
            with ZipFile(path) as pack:
                if writer == fft.export:
                    assert any(b"*0.875*0.1;" in pack.read(name)
                               for name in pack.namelist() if name.endswith(".csh"))
                    data = pack.read(fft.MATERIAL)
                    assert b"1.25*2.0" in data and b"*0.0*clamp(depth" in data
                else:
                    assert b"frameTimeCounter, vec2(2.0, 0.0)" in pack.read(PROGRAM + "fsh")
        bad = Path(tmp) / "bad.zip"
        try:
            export(source, bad, foam_jar=source)
        except ValueError as exc:
            assert "volume" in str(exc)
        else:
            raise AssertionError("Expected missing data to be rejected")
        assert not bad.exists()
        print("3LR passed with no volume, matching Fabric/Forge content and missing volume rejection")


if __name__ == "__main__":
    check(*map(Path, sys.argv[1:]))
