"""Check the opt-in sky export against a supplied local 3LR ZIP."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"))
import export_sky as sky


def check(source):
    before = sha256(source.read_bytes()).digest()
    with TemporaryDirectory() as folder:
        out = Path(folder)/"fixed.zip"
        digest = sky.export(source, out)
        with ZipFile(source) as original, ZipFile(out) as changed:
            assert changed.testzip() is None
            assert original.namelist() == changed.namelist() and original.comment == changed.comment
            assert {k for k in changed.namelist() if original.read(k) != changed.read(k)} == set(sky.DIGESTS)
            stage = changed.read(sky.PASS)
            assert stage.count(b"fppCloudSky=(z0>=1.0 && DH_z0>=1.0);") == 1
            assert stage.count(b"fppCloudSky=(z0>=1.0);") == 1
            assert changed.read(sky.CLOUD).count(b"if(fppCloudSky) lViewPosM=1.0e8;") == 2
            damaged = Path(folder)/"damaged.zip"
            with ZipFile(damaged, "w") as z:
                z.writestr(sky.PASS, original.read(sky.PASS))
                z.writestr(sky.CLOUD, original.read(sky.CLOUD)+b"\n")
        other = Path(folder)/"duplicate.zip"
        for a, b in ((source, source), (source, out), (out, other), (damaged, other)):
            try:
                sky.export(a, b)
            except ValueError:
                continue
            raise AssertionError("Unsafe export accepted")
        assert not other.exists()
        assert sha256(source.read_bytes()).digest() == before and sha256(out.read_bytes()).hexdigest() == digest
    print(source.name, "sky guard and ZIP preservation passed")


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("packs", type=Path, nargs="+")
    for pack in parser.parse_args().packs:
        check(pack)
