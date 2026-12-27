"""Synthetic sprite and resolver fixtures only. No game installation required."""
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import export_item_masks as masks


def png(w, h, kind, raw, bits=8, palette=b"", transparency=b""):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, bits, kind, 0, 0, 0))
    if palette:
        data += chunk(b"PLTE", palette)
    if transparency:
        data += chunk(b"tRNS", transparency)
    return data + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")


def fixture(path):
    with zipfile.ZipFile(path, "x") as z:
        def write(name, obj):
            z.writestr("assets/minecraft/" + name + ".json", json.dumps(obj))

        def model(name):
            return {"type": "minecraft:model", "model": "minecraft:item/" + name}

        z.writestr("version.json", '{"id":"26.4"}')
        z.writestr("assets/minecraft/textures/item/a.png", png(1, 1, 6, bytes([0, 1, 2, 3, 4])))
        z.writestr("assets/minecraft/textures/item/b.png", png(1, 1, 0, bytes([0, 1])))
        write("models/item/base", {"parent": "builtin/generated", "textures": {"layer0": "#src"}})
        write("models/item/a", {"parent": "item/base", "textures": {"src": "item/a"}})
        write("models/item/b", {"parent": "item/a", "textures": {"particle": "minecraft:item/b"}})
        write("models/item/cycle", {"parent": "item/cycle"})
        write("models/item/no", {"parent": "builtin/generated", "textures": {"particle": "#particle"}})
        for key in ("a", "b", "cycle", "no", "missing"):
            write("items/" + key, {"model": model(key)})
        write("items/choice", {"model": {"type": "select", "property": "display_context",
                                        "cases": [{"when": "ground", "model": model("a")}],
                                        "fallback": model("b")}})
        write("items/either", {"model": {"type": "composite", "models": [model("b"), model("a")]}})
        write("items/same", {"model": {"type": "composite", "models": [model("a"), model("a")]}})


class ItemMasks(unittest.TestCase):
    @unittest.skipUnless(os.environ.get("FPP_GAME_26_4"), "optional exact Java 26.4 integration")
    def test_supplied_game(self):
        payload, total = masks.derive(os.environ["FPP_GAME_26_4"])
        self.assertEqual(total, 1686)
        self.assertGreaterEqual(len(payload["masks"]), 1582)
        for name, count in (("apple", 114), ("bread", 138), ("wooden_pickaxe", 68)):
            item = payload["masks"]["minecraft:" + name]
            self.assertEqual((item["width"], item["height"]), (16, 16))
            self.assertEqual(sum(bool(v) for v in item["alpha"]), count)
            self.assertEqual(len(item["rgb"]), 256)
            self.assertTrue(all(0 <= color <= 0xffffff for color in item["rgb"]))

    def test_alpha_palette(self):
        data = png(3, 1, 3, b"\0\x18", 2, bytes(range(9)), bytes([0, 127]))
        frame = masks.frame_zero(data, {})
        self.assertEqual(frame["rgb"], [0x000102, 0x030405, 0x060708])
        self.assertEqual(frame["alpha"], [0, 127, 255])

    def test_truecolor(self):
        data = png(2, 1, 2, bytes([0, 1, 2, 3, 3, 2, 1]), transparency=bytes([0, 1, 0, 2, 0, 3]))
        self.assertEqual(masks.frame_zero(data, {})["alpha"], [0, 255])
        data = png(1, 1, 4, bytes([0, 56, 4]))
        self.assertEqual(masks.frame_zero(data, {}), {"width": 1, "height": 1, "rgb": [0x383838], "alpha": [4]})

    def test_filters_and_frame_zero(self):
        # Reconstructed rows are [10,20], [15,25], [16,32], [20,30], [21,34].
        raw = bytes([0, 10, 20, 1, 15, 10, 2, 1, 7, 3, 12, 4, 4, 1, 4])
        data = png(2, 5, 0, raw)
        self.assertEqual([c & 255 for c in masks.frame_zero(data, {})["rgb"]],
                         [10, 20, 15, 25, 16, 32, 20, 30, 21, 34])
        first = masks.frame_zero(data, {"animation": {"width": 1, "frames": [1, 0]}})
        self.assertEqual([c & 255 for c in first["rgb"]], [10, 15, 16, 20, 21])
        strip = png(1, 2, 6, bytes([0, 1, 2, 3, 7, 0, 4, 5, 6, 8]))
        self.assertEqual(masks.frame_zero(strip, {"animation": {}})["alpha"], [7])

    def test_invalid_pixels(self):
        for data in (png(33, 1, 0, bytes(34)), png(1, 1, 6, bytes(5)), png(1, 1, 0, bytes(500)),
                     png(1, 1, 0, b"\5\0"), png(1, 1, 0, b"\0\1")[:-1]):
            with self.assertRaises(ValueError):
                masks.frame_zero(data, {})
        with self.assertRaises(ValueError):
            masks.frame_zero(png(3, 1, 0, bytes(4)), {"animation": {"width": 2}})

    def test_resolution_and_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            jar = Path(tmp) / "fixture.jar"
            dest = Path(tmp) / "private.json"
            fixture(jar)
            self.assertEqual(masks.export(jar, dest), (4, 8))
            payload = json.loads(dest.read_text(encoding="utf-8"))
            self.assertEqual(payload["format"], "fABsPhysicsPro/item-masks-v1")
            entries = payload["masks"]
            self.assertEqual(set(entries), {"minecraft:a", "minecraft:b", "minecraft:choice", "minecraft:same"})
            self.assertEqual(entries["minecraft:choice"], entries["minecraft:a"])
            self.assertEqual(entries["minecraft:a"]["rgb"], [0x010203])
            self.assertEqual(entries["minecraft:b"]["rgb"], [0x010101])
            with self.assertRaises(FileExistsError):
                masks.export(jar, dest)
            with self.assertRaises(ValueError):
                masks.export(jar, jar)
            other = Path(tmp) / "other.jar"
            with zipfile.ZipFile(other, "x") as z:
                z.writestr("version.json", '{"id":"26.3"}')
            with self.assertRaises(ValueError):
                masks.derive(other)


if __name__ == "__main__":
    unittest.main()
