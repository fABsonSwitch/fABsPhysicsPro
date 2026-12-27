import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import export_item_depths as depths


def png(kind, pixel, alpha=b"", palette=b"", bits=8):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    result = b"\x89PNG\r\n\x1a\n"
    result += chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, bits, kind, 0, 0, 0))
    if palette:
        result += chunk(b"PLTE", palette)
    if alpha:
        result += chunk(b"tRNS", alpha)
    return result + chunk(b"IDAT", zlib.compress(b"\0" + pixel)) + chunk(b"IEND", b"")


def model(name):
    return {"type": "minecraft:model", "model": "minecraft:item/" + name}


def fixture(path, version="26.4"):
    with zipfile.ZipFile(path, "x") as z:
        def write(name, value):
            z.writestr(f"assets/minecraft/{name}.json", json.dumps(value))
        z.writestr("version.json", json.dumps({"id": version}))
        z.writestr("assets/minecraft/textures/item/light.png", png(0, b"\x80", b"\0\0"))
        z.writestr("assets/minecraft/textures/item/blank.png", png(6, bytes(4)))
        write("models/item/plane", {"parent": "builtin/generated", "textures": {"layer0": "#color"},
                                     "display": {"ground": {"scale": [.5, .5, .5]}}})
        write("models/item/flat", {"parent": "item/plane", "textures": {"color": "item/light"}})
        write("models/item/two", {"parent": "item/flat", "textures": {"layer1": "item/light"}})
        write("models/item/blank", {"parent": "item/plane", "textures": {"color": "item/blank"}})
        write("models/item/cube", {"display": {"ground": {"scale": [.25, .25, .25]}},
                                   "elements": [{"from": [0, 0, 0], "to": [16, 16, 16],
                                                 "faces": {"up": {"texture": "#side"}}}]})
        write("models/item/only_north", {"elements": [{"from": [1, 2, 3], "to": [4, 5, 6],
                                                       "faces": {"north": {"texture": "#side"}}}]})
        write("models/item/raised", {"parent": "item/cube", "display": {"ground": {
            "translation": [0, 0, 8], "scale": [1, 1, -.25]}}})
        write("models/item/cycle", {"parent": "item/cycle"})
        write("models/item/tilted", {"parent": "item/cube", "display": {"ground": {"rotation": [90, 0, 0]}}})
        for name in ("flat", "two", "blank", "cube", "only_north", "raised", "cycle", "tilted", "missing"):
            write("items/"+name, {"model": model(name)})
        write("items/context", {"model": {"type": "minecraft:select", "property": "minecraft:display_context",
            "cases": [{"when": ["gui", "ground"], "model": model("flat")}], "fallback": model("cube")}})
        write("items/holder", {"model": {"type": "minecraft:condition", "property": "minecraft:using_item",
            "on_false": model("flat"), "on_true": model("cube")}})
        for name, alt in (("unknown", "cube"), ("equal", "flat")):
            write("items/"+name, {"model": {"type": "minecraft:condition", "property": "minecraft:broken",
                "on_false": model("flat"), "on_true": model(alt)}})
        write("items/combined", {"model": {"type": "minecraft:composite",
                                           "models": [model("cube"), model("raised")]}})
        write("items/special", {"model": {"type": "minecraft:special", "base": "minecraft:item/cube"}})
        write("items/unsafe", {"model": model("../item/cube")})


class Depths(unittest.TestCase):
    def test_pixels(self):
        self.assertTrue(depths.sprite_visible(png(0, b"\x01", b"\0\0")))
        self.assertFalse(depths.sprite_visible(png(0, b"\0", b"\0\0")))
        self.assertTrue(depths.sprite_visible(png(3, b"\x80", b"\0", bytes(6), 1)))
        self.assertFalse(depths.sprite_visible(png(3, b"\0", b"\0", bytes(3), 4)))
        self.assertFalse(depths.sprite_visible(png(4, b"\xff\0")))
        self.assertRaises(ValueError, depths.sprite_visible, png(6, bytes(4))[:-1])

    def test_selection(self):
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp)/"game.jar"
            fixture(source)
            data, total = depths.derive(source)
            self.assertEqual(total, 16)
            self.assertEqual(data["format"], "fABsPhysicsPro/item-depths-v1")
            self.assertEqual(data["depths"], {
                "minecraft:flat": .03125,
                "minecraft:two": .03131251037120819,
                "minecraft:blank": .030624985694885254,
                "minecraft:cube": .25,
                "minecraft:only_north": 0.,
                "minecraft:raised": .25,
                "minecraft:combined": .75,
                "minecraft:context": .03125,
                "minecraft:holder": .03125,
                "minecraft:equal": .03125,
            })

    def test_exclusive_output_and_version(self):
        with tempfile.TemporaryDirectory() as temp:
            source, output = Path(temp)/"input.jar", Path(temp)/"output.json"
            fixture(source)
            original = source.read_bytes()
            cli = [sys.executable, "-B", str(ROOT/"tools/export_item_depths.py"), str(source), str(output)]
            subprocess.run(cli, check=True, capture_output=True)
            first = output.read_bytes()
            self.assertNotEqual(subprocess.run(cli, capture_output=True).returncode, 0)
            self.assertEqual(output.read_bytes(), first)
            self.assertEqual(source.read_bytes(), original)
            self.assertEqual(set(json.loads(first)), {"format", "depths"})
            self.assertRaises(ValueError, depths.export, source, source)
            other = Path(temp)/"other.jar"
            fixture(other, "26.5")
            self.assertRaises(ValueError, depths.derive, other)

    @unittest.skipUnless(os.environ.get("FPP_GAME_26_4"), "optional exact Java 26.4 integration")
    def test_supplied_game(self):
        data, total = depths.derive(Path(os.environ["FPP_GAME_26_4"]))
        values = data["depths"]
        self.assertEqual((total, len(values)), (1686, 1562))
        self.assertEqual(sum(x > .0625 for x in values.values()), 793)
        for item in ("diamond", "spyglass", "trident", "iron_ingot", "stick", "bow"):
            self.assertEqual(values["minecraft:"+item], .03125)
        for item in ("stone", "oak_planks", "oak_slab"):
            self.assertEqual(values["minecraft:"+item], .25)
        for item in ("chest", "shield", "diamond_helmet", "air"):
            self.assertNotIn("minecraft:"+item, values)


if __name__ == "__main__":
    unittest.main()
