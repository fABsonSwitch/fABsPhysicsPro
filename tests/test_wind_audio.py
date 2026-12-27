"""Optional arguments are paths to the supplied Fabric and Forge JARs."""
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from uuid import UUID
import warnings
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import export_wind_audio as wind  # noqa: E402


JARS = []


def fixture(missing=False, duplicate=False, redirected=False):
    data = BytesIO()
    name = "splash_0" if redirected else "wind"
    with ZipFile(data, "w") as source:
        source.writestr(wind.DEFINITIONS, json.dumps({"wind": {"sounds": [f"physicsmod:{name}"]}}))
        if not missing:
            source.writestr(wind.SOURCE, bytes(773256))
        if duplicate:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", UserWarning)
                source.writestr(wind.SOURCE, b"duplicate")
    data.seek(0)
    return data


class WindPackTests(unittest.TestCase):
    def test_missing(self):
        with self.assertRaisesRegex(ValueError, "Missing"):
            wind.pack_bytes(fixture(missing=True))

    def test_duplicate(self):
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            wind.pack_bytes(fixture(duplicate=True))

    def test_redirected(self):
        with self.assertRaisesRegex(ValueError, "event"):
            wind.pack_bytes(fixture(redirected=True))

    def test_wrong_clip(self):
        with self.assertRaisesRegex(ValueError, "differs"):
            wind.pack_bytes(fixture())

    def test_local_pcm(self):
        if not JARS:
            self.skipTest("No supplied v190b archive passed")
        try:
            import soundfile
        except ImportError:
            self.skipTest("Install soundfile to test native pitch export")
        with TemporaryDirectory() as folder:
            baseline = None
            for index, source in enumerate(JARS):
                path = Path(folder) / str(index) / "wind.pcm"
                digest = wind.export_pcm(source, path)
                data = path.read_bytes()
                self.assertEqual(data[:8], b"FPPWIND1")
                self.assertEqual(len(data), 8 + 2776095 * 2)
                self.assertEqual(sha256(data).hexdigest(), digest)
                if baseline is not None:
                    self.assertEqual(digest, baseline)
                baseline = digest
                with self.assertRaises(FileExistsError):
                    wind.export_pcm(source, path)

    def test_loader_inputs(self):
        if not JARS:
            self.skipTest("No supplied v190b archive passed")
        out = ROOT / "build" / "audio-test"
        out.mkdir(exist_ok=True, parents=True)
        baseline = wind.pack_bytes(JARS[0])
        for source in JARS:
            self.assertEqual(wind.pack_bytes(source), baseline)
            with ZipFile(source) as jar, ZipFile(BytesIO(baseline)) as pack:
                path = wind.RESOURCE + ".ogg"
                self.assertEqual(sorted(pack.namelist()), ["manifest.json", path, "sounds/sound_definitions.json"])
                clip = pack.read(path)
                self.assertEqual(clip, jar.read(wind.SOURCE))
                self.assertEqual(clip[28:35], b"\x01vorbis")
                self.assertEqual(clip[39], 1)
                self.assertEqual(int.from_bytes(clip[40:44], "little"), 44100)
                page = clip.rindex(b"OggS")
                self.assertEqual(int.from_bytes(clip[page+6:page+14], "little"), 2776095)
                definitions = json.loads(pack.read("sounds/sound_definitions.json"))["sound_definitions"]
                self.assertEqual(list(definitions), ["fabsphysicspro.weather.wind"])
                event = definitions[wind.EVENT]
                self.assertEqual(event["category"], "weather")
                self.assertEqual(len(event["sounds"]), 1)
                self.assertEqual(event["sounds"][0]["name"] + ".ogg", path)
                self.assertIs(event["sounds"][0]["is3D"], False)
                manifest = json.loads(pack.read("manifest.json"))
                self.assertNotEqual(UUID(manifest["header"]["uuid"]), UUID(manifest["modules"][0]["uuid"]))
        with TemporaryDirectory(dir=out) as temp:
            dest = Path(temp) / "private.mcpack"
            self.assertEqual(wind.export(JARS[0], dest), sha256(baseline).hexdigest())
            with self.assertRaises(FileExistsError):
                wind.export(JARS[0], dest)
            self.assertEqual(dest.read_bytes(), baseline)


if __name__ == "__main__":
    JARS = sys.argv[1:]
    unittest.main(argv=[sys.argv[0]])
