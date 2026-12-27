"""Check privately supplied Photon packs. No shader code is bundled."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import export_photon as ep
import shader_profile
import shader_cache


def expand(z, entry, parents=()):
    if entry in parents or len(parents) > 80:
        raise ValueError("Recursive shader include")
    def sub(match):
        path = match[1]
        name = "shaders"+path if path.startswith("/") else entry.rsplit("/", 1)[0]+"/"+path
        return expand(z, name, parents+(entry,))+"\n"
    return re.sub(r'^[ \t]*#include\s+"([^"]+)"', sub, z.read(entry).decode(), flags=re.M)


def check(path, gpu):
    shader_cache.CACHE.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=shader_cache.CACHE) as directory:
        assert shader_cache.prepare(path, shader_cache.Settings(mode="fft",ripple_size=256), cache_dir=directory)["status"] == "fallback"
        built = shader_cache.prepare(path, cache_dir=directory)
        assert built["status"] == "created"
        hit = shader_cache.prepare(path, cache_dir=directory)
        assert hit["status"] == "hit" and hit["sha256"] == built["sha256"]
    previous = sha256(path.read_bytes()).digest()
    info = shader_profile.inspect_pack(path)
    assert info["exporter_candidate"] == "export_photon.py", info
    with TemporaryDirectory() as directory:
        root = Path(directory)
        dest = root/"waves.zip"
        ep.export(path, dest, origin=(608, -3552))
        result = shader_profile.inspect_pack(dest)
        assert result["family"] == "photon-adapted-layout" and not result["issues"], result
        assert result["exporter_candidate"] is None
        with ZipFile(path) as src, ZipFile(dest) as z:
            assert z.testzip() is None
            assert {n for n in src.namelist() if src.read(n) != z.read(n)} == {
                ep.ENTRY+"vsh", ep.ENTRY+"fsh", ep.PROPERTIES}
            for suffix in ("vsh", "fsh"):
                water = expand(z, ep.ENTRY+suffix)
                assert water.count("uniform sampler2D colortex22;") == 1
                # Standalone driver compilation has no Iris/Arke built-ins.
                water = water.replace("\n", "\n#define MC_HAND_DEPTH 0.125\n#define MC_SHADOW_QUALITY 1.0\n", 1)
                (root/("water."+suffix)).write_text(water, encoding="utf-8")
                (root/("clock."+suffix)).write_bytes(z.read(ep.CLOCK+suffix))
        for source, target, error in ((path, path, FileExistsError), (dest, root/"again.zip", ValueError)):
            try:
                ep.export(source, target)
            except error:
                pass
            else:
                raise AssertionError("Overwrote input or adapted twice")
        if gpu:
            subprocess.run([gpu.resolve(), root, "--water"], check=True)
    assert sha256(path.read_bytes()).digest() == previous
    print(info["family"], "passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="+")
    parser.add_argument("--gpu", type=Path)
    args = parser.parse_args()
    for path in args.source:
        check(path, args.gpu)
