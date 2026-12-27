"""Run with zero or more user-provided v190b JAR paths. Never launches either game."""
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest
from uuid import UUID
import warnings
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import export_water_audio as water  # noqa: E402


JARS = []
STAGING = ROOT / "build" / "audio-test"


def fixture(missing=False, duplicate=False, wind=False):
    data = BytesIO()
    refs = [f"physicsmod:splash_{i}" for i in range(3)]
    if wind:
        refs[1] = "physicsmod:wind"
    with ZipFile(data, "w") as jar:
        jar.writestr("assets/physicsmod/sounds.json", json.dumps({"splash_sound": {"sounds": refs}}))
        for index, length in enumerate((30080, 32502, 31074)):
            if not missing or index != 1:
                jar.writestr(f"assets/physicsmod/sounds/splash_{index}.ogg", bytes(length))
        if duplicate:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", UserWarning)
                jar.writestr("assets/physicsmod/sounds/splash_0.ogg", b"duplicate")
    data.seek(0)
    return data


class ExportTests(unittest.TestCase):
    def test_missing(self):
        with self.assertRaisesRegex(ValueError, "Missing"):
            water.pack_bytes(fixture(missing=True))

    def test_duplicate(self):
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            water.pack_bytes(fixture(duplicate=True))

    def test_event_redirection(self):
        with self.assertRaisesRegex(ValueError, "event"):
            water.pack_bytes(fixture(wind=True))

    def test_wrong_audio_even_at_expected_size(self):
        with self.assertRaisesRegex(ValueError, "audio"):
            water.pack_bytes(fixture())

    def test_no_partial_output(self):
        STAGING.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=STAGING) as d:
            target = Path(d) / "bad.mcpack"
            with self.assertRaises(ValueError):
                water.export(fixture(), target)
            self.assertFalse(target.exists())
            with self.assertRaisesRegex(ValueError, "mcpack"):
                water.export(fixture(), target.with_suffix(".zip"))

    def test_supplied_archives(self):
        if not JARS:
            self.skipTest("Pass the local JAR paths for the exact audio and archive checks")
        payloads = [water.pack_bytes(path) for path in JARS]
        for path, payload in zip(JARS, payloads):
            self.assertEqual(payloads[0], payload)
            with ZipFile(path) as original, ZipFile(BytesIO(payload)) as pack:
                self.assertIsNone(pack.testzip())
                defs = "sounds/sound_definitions.json"
                stems = [f"sounds/fabsphysicspro/water/splash_{i}" for i in range(3)]
                self.assertCountEqual(pack.namelist(), ["manifest.json", defs] + [s + ".ogg" for s in stems])
                manifest = json.loads(pack.read("manifest.json"))
                self.assertEqual(manifest["format_version"], 2)
                self.assertEqual([m["type"] for m in manifest["modules"]], ["resources"])
                self.assertNotEqual(UUID(manifest["header"]["uuid"]), UUID(manifest["modules"][0]["uuid"]))
                events = json.loads(pack.read(defs))["sound_definitions"]
                self.assertEqual(list(events), ["fabsphysicspro.water.splash"])
                event = events["fabsphysicspro.water.splash"]
                self.assertEqual(event["category"], "ambient")
                self.assertEqual([event["min_distance"], event["max_distance"]], [0, 16])
                self.assertEqual(event["sounds"], stems)
                for i, samples in enumerate((38672, 43143, 38513)):
                    b = pack.read(stems[i] + ".ogg")
                    self.assertEqual(b, original.read(f"assets/physicsmod/sounds/splash_{i}.ogg"))
                    self.assertTrue(b.startswith(b"OggS"))
                    ident = b.index(b"\x01vorbis") + 7
                    self.assertEqual(struct.unpack_from("<IBI", b, ident), (0, 1, 44100))
                    self.assertEqual(struct.unpack_from("<Q", b, b.rindex(b"OggS") + 6)[0], samples)

    def test_exclusive_file(self):
        if not JARS:
            self.skipTest("Pass the local JAR paths for a file export")
        STAGING.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=STAGING) as d:
            target = Path(d) / "local.mcpack"
            digest = water.export(JARS[0], target)
            with self.assertRaises(FileExistsError):
                water.export(JARS[-1], target)
            self.assertEqual(sha256(target.read_bytes()).hexdigest(), digest)


if __name__ == "__main__":
    JARS = [Path(p) for p in sys.argv[1:]]
    unittest.main(argv=[sys.argv[0]], verbosity=2)
