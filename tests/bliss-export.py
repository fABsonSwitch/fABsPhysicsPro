"""Local integration checks using privately installed Bliss and v190b archives."""
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from export_bliss import export, ENTRY, PROGRAM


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
                for ext in ("vsh", "fsh"):
                    assert pack.read(ENTRY + ext).count(b"#define FPP_FOAM") == bool(jar)
                assert pack.read("shaders/shaders.properties").count(b"texture.gbuffers.fppNoise =") == bool(jar)
                assert pack.read(PROGRAM + "fsh").count(b"fppApplyClassicFoam(gl_FragData[0]") == (2 if jar else 0)
                assert ("shaders/texture/fpp-foam.dat" in pack.namelist()) == bool(jar)
                if jar:
                    current = {s.filename: (s.file_size, s.CRC) for s in pack.infolist()}
                    if signature is not None:
                        assert signature == current
                    signature = current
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
