"""Offline tests. Optional local source checks use --bliss, --bliss-3lr and --foam-jar."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import shader_cache as cache

WATER = "shaders/world0/gbuffers_water."
BOTH = ("vsh","fsh")


def example(path, header="", comment=b""):
    with ZipFile(path,"x") as pack:
        for ext in BOTH:
            pack.writestr(WATER+ext,header+"\nvoid main() {}")
        pack.comment = comment


def synthetic_export(src, folder, settings, jar):
    # Exercise the real detector, verification, keying and publication using
    # tiny invented inputs. The optional tests below run the actual exporters.
    dest = folder/"fixture.zip"
    with ZipFile(dest,"x") as z:
        for ext in BOTH:
            impl = "dimensions/all_translucent."+ext
            z.writestr(WATER+ext,'#define FPP_CLASSIC_SURFACE\n#include "/'+impl+'"')
            z.writestr("shaders/"+impl, "void main() {}")
        z.writestr("shaders/world0/deferred4.fsh", "void main() {}")
        z.comment = struct.pack("<ii",*settings.origin)+b"fABsPhysicsPro/Bliss-depth-v2"
    return dest


class CacheTest(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory(dir=cache._cache_dir(cache.CACHE))
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.path = self.root/"original.zip"
        self.folder = self.root/"entries"
        example(self.path)

    def prepare(self, path=None, config=cache.Settings(), jar=None):
        return cache.prepare(path or self.path, config, foam_jar=jar, cache_dir=self.folder)

    def use_fixture(self):
        with ZipFile(self.path) as z:
            _, digest = cache.shader_profile._read(z)
        mock = patch.dict(cache.shader_profile.BLISS, {digest:"bliss-2.1.2"})
        mock.start()
        self.addCleanup(mock.stop)
        stage = patch.object(cache, "_build", side_effect=synthetic_export)
        self.addCleanup(stage.stop)
        return stage.start()

    def test_unknown_and_api_fallback(self):
        bogus = self.root/"Bliss-v2.1.2-3LR.zip"
        example(bogus, "// Complementary Shaders by EminGT //\n#ifdef PHYSICS_OCEAN_V3\n"
                "vec4 position=physics_oceanVertex(p);\n#endif")
        for source in (self.path,bogus):
            before = source.read_bytes()
            result = self.prepare(source)
            self.assertEqual(result["status"],"fallback")
            self.assertEqual(result["effect_support"],"unverified")
            self.assertEqual(Path(result["path"]),source)
            self.assertEqual(before,source.read_bytes())
            self.assertFalse(self.folder.exists())

    def test_unsafe_layout(self):
        unsafe = self.root/"bad.zip"
        with ZipFile(unsafe,"x") as pack:
            pack.writestr("../x", b"x")
        with self.assertRaises(ValueError):
            self.prepare(unsafe)
        self.assertFalse(self.folder.exists())
        with self.assertRaises(ValueError):
            cache._cache_dir(cache.ROOT/"forbidden")
        with self.assertRaises(ValueError):
            cache._cache_dir(cache.CACHE/".."/"forbidden")

    def test_options(self):
        for kwargs in (dict(mode="other"),dict(ripple_size=3),dict(heading=float("nan")),
                       dict(origin=(True,1)),dict(origin=(3,30000001)),dict(detail=-1),
                       dict(liquid="raw",radius=.1),dict(mode="fft",wind=True),
                       dict(mode="fft",resolution=16),dict(foam_amount=1.3)):
            with self.assertRaises(ValueError):
                cache.Settings(**kwargs).normalized(None)
        self.assertEqual(cache.Settings(mode="fft",heading=-10).normalized(None).heading,350.)

    def test_keys(self):
        builder = self.use_fixture()
        first = self.prepare()
        self.assertEqual(first["status"],"created")
        clone = self.root/"renamed.zip"
        clone.write_bytes(self.path.read_bytes())
        self.assertEqual(self.prepare(clone)["status"],"hit")
        self.assertEqual(builder.call_count,1)
        repacked = self.root/"same-shaders.zip"
        example(repacked,comment=b"different archive bytes")
        ids = [first["key"],self.prepare(repacked)["key"],
               self.prepare(config=cache.Settings(origin=(1,-4)))["key"]]
        for attribute in ("VERSION","_tools","_release"):
            replacement = 99 if attribute=="VERSION" else lambda:"changed"
            with patch.object(cache,attribute,replacement):
                ids.append(self.prepare()["key"])
        for data in (b"one", b"two"):
            jar = self.root/(data.decode()+".jar")
            jar.write_bytes(data)
            ids.append(self.prepare(jar=jar)["key"])
        self.assertEqual(len(set(ids)),len(ids))
        self.assertEqual(self.prepare()["key"],first["key"])
        self.assertEqual(self.prepare(config=cache.Settings(mode="fft"))["status"],"fallback")

    def test_repair_never_replaces_existing_files(self):
        self.use_fixture()
        first = Path(self.prepare()["path"])
        first.write_bytes(b"corrupt test fixture")
        second = Path(self.prepare()["path"])
        self.assertNotEqual(first,second)
        self.assertEqual(first.read_bytes(),b"corrupt test fixture")
        receipt = second.with_name("manifest.json")
        receipt.write_bytes(b"{}")
        third = Path(self.prepare()["path"])
        self.assertNotEqual(second,third)
        self.assertEqual(receipt.read_bytes(),b"{}")
        self.assertEqual(self.prepare()["status"],"hit")
        self.assertEqual(self.prepare(third)["status"],"fallback")

    def test_interrupted_or_invalid_export(self):
        builder = self.use_fixture()
        original = self.path.read_bytes()
        for problem in (ValueError("interrupted"),lambda *args:self.path):
            builder.side_effect = problem
            with self.assertRaises(ValueError):
                self.prepare()
            self.assertEqual(list(self.folder.iterdir()),[])
            self.assertEqual(original,self.path.read_bytes())


def local(path, cfg, jar=None):
    before = sha256(path.read_bytes()).digest()
    with TemporaryDirectory(dir=cache._cache_dir(cache.CACHE)) as tmp:
        first = cache.prepare(path,cfg,foam_jar=jar,cache_dir=tmp)
        assert first["status"]=="created", first
        artifact = Path(first["path"])
        receipt = json.loads(artifact.with_name("manifest.json").read_bytes())
        assert receipt["sha256"]==first["sha256"]==sha256(artifact.read_bytes()).hexdigest()
        with patch.object(cache,"_build",side_effect=AssertionError("unexpected rebuild")):
            assert cache.prepare(path,cfg,foam_jar=jar,cache_dir=tmp)==dict(first,status="hit")
        assert before == sha256(path.read_bytes()).digest()
        assert sorted(p.name for p in artifact.parent.iterdir())==["adapted.zip","manifest.json"]
        assert len(list(Path(tmp).iterdir()))==1
        print("Private create, verify, reuse and source integrity passed",first["family"],cfg.mode,bool(jar))


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bliss",type=Path)
    parser.add_argument("--bliss-3lr",type=Path)
    parser.add_argument("--makeup",type=Path)
    parser.add_argument("--spooklementary",type=Path)
    parser.add_argument("--foam-jar",type=Path)
    args = parser.parse_args()
    if args.foam_jar and not args.bliss_3lr:
        parser.error("--foam-jar requires --bliss-3lr for the combined test")
    if not unittest.main(argv=[sys.argv[0]],exit=False).result.wasSuccessful():
        sys.exit(1)
    for path in (args.makeup,args.spooklementary):
        if path:
            local(path,cache.Settings(origin=(608,-3552)))
            assert cache.prepare(path,cache.Settings(mode="fft"))["status"]=="fallback"
    if args.bliss:
        local(args.bliss,cache.Settings())
    if args.bliss_3lr:
        local(args.bliss_3lr,cache.Settings())
        local(args.bliss_3lr,cache.Settings(origin=(1,-2),ripple_size=256,sky=True),args.foam_jar)
        local(args.bliss_3lr,cache.Settings(mode="fft",origin=(608,-3552),ripple_size=512,
                                           wind=True,liquid="filtered",debris=True,sky=True),args.foam_jar)
