"""Offline checks. Optional inputs are the original 3LR ZIP and the user's v190b JAR."""
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import export_ripples as bridge  # noqa: E402

SOURCES = []


class BridgeTests(unittest.TestCase):
    def test_contract(self):
        effect = json.loads(bridge.helper("signal.json"))["particle_effect"]
        self.assertEqual(effect["description"]["identifier"], "fabsphysicspro:ripple_signal")
        components = effect["components"]
        self.assertEqual(components["minecraft:emitter_rate_instant"]["num_particles"], 1)
        uv = components["minecraft:particle_appearance_billboard"]["uv"]
        self.assertEqual((uv["texture_width"], uv["texture_height"]), (2048, 2048))
        self.assertEqual(uv["uv_size"], [1, 1])
        self.assertEqual(uv["uv"], ["v.fpp_ru", "v.fpp_rv"])
        receive = bridge.helper("receive.glsl")
        limit = re.search(r"if \(corner\.x < ([0-9.]+) && corner\.y < ([0-9.]+)\)", receive)
        self.assertIsNotNone(limit)
        x_limit, y_limit = map(float, limit.groups())
        self.assertEqual(sum(x < x_limit and y < y_limit for x in (0,1) for y in (0,1)), 1)
        self.assertEqual(components["minecraft:particle_appearance_tinting"]["color"],
                         ["v.fpp_rr", "v.fpp_rg", "v.fpp_rb", "v.fpp_ra"])

    def test_bad_anchor(self):
        with self.assertRaises(ValueError):
            bridge.once("main main", "main", "break")

    def test_private_export(self):
        if not SOURCES:
            self.skipTest("No original 3LR provided")
        original = SOURCES[0]
        before = sha256(original.read_bytes()).digest()
        tmp = ROOT / "build" / "ocean-id01"
        tmp.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(dir=tmp) as name:
            folder = Path(name)
            for active, size in ((False, 256), (True, 512), (True, 2048)):
                output = folder / f"test-{size}.zip"
                foam = SOURCES[1] if len(SOURCES)>1 and size==2048 else None
                bridge.export(original, output, (-24, 35), 0.5, foam, active, size, 62)
                with ZipFile(output) as result:
                    self.assertIsNone(result.testzip())
                    self.assertEqual(len(result.namelist()), len(set(result.namelist())))
                    self.assertEqual(result.comment, b"FPP-ripples"+struct.pack("<ii", -24, 35)+b"fABsPhysicsPro/Bliss-depth-v2")
                    read = lambda key: result.read(key).decode()
                    self.assertIn("fppRippleInbox", read(bridge.PROPERTIES))
                    self.assertIn("fppReceiveRipple()", read(bridge.PARTICLES))
                    self.assertIn("corner.x < 0.5 && corner.y < 0.5", read(bridge.RECEIVE))
                    self.assertEqual("fppReceipt(COLOR)" in read(bridge.FINAL), not active)
                    self.assertIn("colortex23", read(bridge.base.PROGRAM+"fsh"))
                    self.assertIn("colortex22", read(bridge.base.PROGRAM+"vsh"))
                    if foam:
                        self.assertIn("FPP_FOAM", read(bridge.base.ENTRY+"vsh"))
                    passes = sorted(n for n in result.namelist()
                                    if re.fullmatch(r"shaders/world0/deferred(?:[5-9]|10|11)\.csh", n))
                    self.assertEqual(len(passes), 7 if active else 0)
                    for key in passes+([bridge.RECEIVE, "shaders/lib/fpp_ripple_water.glsl"] if active else []):
                        text = read(key)
                        self.assertNotRegex(text, r"@[A-Z]+@")
                        self.assertEqual(text.count("{"), text.count("}"))
                    if active:
                        for i in range(5):
                            self.assertIn(f"stageIndex = {i};", read(f"shaders/world0/deferred{i+7}.csh"))
                        self.assertIn(f"{size} {size+1}", read(bridge.PROPERTIES))
                        self.assertEqual(read(bridge.base.PROGRAM+"fsh").count("n=fppRippleNormal("), 2)
                        self.assertEqual(read(bridge.base.PROGRAM+"vsh").count("* fppRippleHeight("), 2)
                with self.assertRaises(ValueError):
                    bridge.export(original, output)
            invalid = folder / "invalid.zip"
            with self.assertRaises(ValueError):
                bridge.export(original, invalid, simulation=True, size=123)
            self.assertFalse(invalid.exists())
        self.assertEqual(before, sha256(original.read_bytes()).digest())


if __name__ == "__main__":
    SOURCES = [Path(a) for a in sys.argv[1:]]
    unittest.main(argv=[sys.argv[0]])
