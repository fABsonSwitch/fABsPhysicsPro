"""Synthetic wearables only. No game files or installation required."""
import contextlib
import io
import json
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest
from unittest import mock
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import export_cloth_library as library


def png(width=1, height=1, shade=0):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    rows = (b"\0" + bytes([shade, 0, 0, 255])*width)*height
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def dae(points="0 0 0 1 0 0 0 1 0", uv="0 0 1 0 0 1"):
    return f"""<COLLADA><library_geometries><geometry name="Cape"><mesh>
<source id="p"><float_array>{points}</float_array><technique_common><accessor stride="3"/></technique_common></source>
<source id="t"><float_array>{uv}</float_array><technique_common><accessor stride="2"/></technique_common></source>
<source id="c"><float_array>1 0 0 1</float_array><technique_common><accessor stride="4"/></technique_common></source>
<vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
<triangles count="1"><input semantic="VERTEX" source="#v" offset="0"/>
<input semantic="TEXCOORD" source="#t" offset="1"/><input semantic="COLOR" source="#c" offset="2"/>
<p>0 0 0 1 1 0 2 2 0</p></triangles></mesh></geometry></library_geometries></COLLADA>"""


class ClothLibrary(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.base = Path(folder.name).resolve()
        self.source = self.base / "source"
        self.source.mkdir()
        self.output = self.base / "staged"

    def add(self, name, rules=None, image=None, model=None):
        (self.source / f"{name}.dae").write_text(model or dae(), encoding="utf-8")
        if image is not False:
            (self.source / f"{name}.png").write_bytes(image or png())
        if rules is not None:
            (self.source / f"{name}.rules").write_text(json.dumps(rules), encoding="utf-8")

    def config(self, data):
        path = self.base / "assignments.json"
        path.write_bytes(data if isinstance(data, bytes) else json.dumps(data).encode())
        return path

    def files(self, folder):
        return {p.relative_to(folder).as_posix(): p.read_bytes() for p in folder.rglob("*") if p.is_file()}

    def rejects(self, pattern, config=None):
        before = sorted(p.name for p in self.base.iterdir())
        with self.assertRaisesRegex(ValueError, pattern):
            library.export(self.source, self.output, config)
        self.assertEqual(sorted(p.name for p in self.base.iterdir()), before)

    def test_layout_names_and_untouched_source(self):
        self.add("cape", image=png(shade=1))
        self.add("Röd Cape! 2", {"category": "Back", "parts": ["body"]}, png(shade=2))
        (self.source / "notes.txt").write_text("ignored")
        before = self.files(self.source)
        names, missing = library.export(self.source, self.output)
        self.assertEqual((sorted(names), missing), (["Röd Cape! 2", "cape"], []))
        stem = library.safe_stem("Röd Cape! 2")
        self.assertRegex(stem, r"^rod_cape_2-[0-9a-f]{10}$")
        staged = self.files(self.output)
        self.assertEqual(set(staged), {f"config/cloth/{s}.json" for s in ("cape", stem)} |
                         {f"resource_pack/textures/fpp/cloth/{s}.png" for s in ("cape", stem)})
        model = json.loads(staged[f"config/cloth/{stem}.json"])
        self.assertEqual((model["name"], model["rules"]["category"]), ("Röd Cape! 2", "Back"))
        self.assertEqual(model["format"], library.piece.FORMAT)
        self.assertEqual(staged[f"resource_pack/textures/fpp/cloth/{stem}.png"], png(shade=2))
        self.assertNotIn(str(self.base).encode(), b"".join(staged.values()))
        self.assertEqual(self.files(self.source), before)
        library.export(self.source, self.base / "again")
        self.assertEqual(self.files(self.base / "again"), staged)

    def test_safe_stems(self):
        names = ["Cape", "CAPE", "ca pe", "ca.pe", "con", "NUL", "com1", "lpt9", "Ünïcode", "日本", "帽子",
                 "../up", "-", "a"*81, "a"*82, "B"*200]
        stems = [library.safe_stem(n) for n in names]
        self.assertEqual(len(set(stems)), len(names))
        for stem in stems:
            self.assertTrue(re.fullmatch(r"[a-z0-9_-]{1,80}", stem), stem)
            self.assertNotIn(stem, library.RESERVED)
        self.assertEqual(library.safe_stem("a"*80), "a"*80)
        self.assertEqual(library.safe_stem("Cape"), stems[0])

    def test_stem_collision(self):
        self.add("Cape")
        self.add(library.safe_stem("Cape"))
        self.rejects("same output name")

    def test_existing_or_unsafe_destination(self):
        self.add("cape")
        self.output.mkdir()
        self.rejects("new directory")
        (self.output / "mine.txt").write_text("keep")
        self.rejects("new directory")
        self.assertEqual(self.files(self.output), {"mine.txt": b"keep"})
        for target, reason in ((self.source / "out", "outside the source"),
                               (self.base / "none/out", "parent must already exist"),
                               (library.ROOT / "tools/new-cloth-output", "outside the project")):
            with self.assertRaisesRegex(ValueError, reason):
                library.export(self.source, target)
            self.assertFalse(target.exists())

    def test_all_bad_pieces_are_reported(self):
        self.add("good")
        self.add("no-image", image=False)
        self.add("cut", image=png()[:-5])
        self.add("not-png", image=b"text")
        self.add("broken", model="<COLLADA>")
        self.rejects(r"(?s)nothing exported.*broken\.dae.*cut\.dae.*no-image\.dae.*not-png\.dae")

    def test_client_limits(self):
        cases = (dict(rules={"parts": "body"}), dict(rules={"category": ""}), dict(rules={"dynamic": 1}),
                 dict(rules={"hideArmor": [""]}), dict(rules={"specialTexture": None}),
                 dict(model=dae("0 0 0 0 0 0 0 1 0")), dict(model=dae("0 0 0 64 0 0 0 1 0")),
                 dict(model=dae(uv="0 0 65 0 0 1")))
        for case in cases:
            with self.subTest(case=str(case)[:60]):
                self.add("cape", **case)
                self.rejects("cape.dae")
                (self.source / "cape.rules").unlink(missing_ok=True)

    def test_special_texture_needs_no_companion(self):
        self.add("hood", {"specialTexture": "minecraft:playerskin"}, False)
        library.export(self.source, self.output)
        self.assertEqual(set(self.files(self.output)), {"config/cloth/hood.json"})

    def test_piece_count(self):
        self.rejects("no .dae")
        self.add("a")
        self.add("b")
        with mock.patch.object(library, "MAX_PIECES", 1):
            self.rejects("at most 1")

    def test_config_is_copied_unchanged(self):
        self.add("Cape")
        data = (b'\xef\xbb\xbf{ "range":48.0,\r\n"entityCustomizations":'
                b'{"physicsmod:yourself":{"body":["Cape","Gone"]}}, "extra":1}\r\n')
        _, missing = library.export(self.source, self.output, self.config(data))
        self.assertEqual(missing, ["Gone"])
        self.assertEqual((self.output / "config/physics_cloth_config.json").read_bytes(), data)

    def test_invalid_config(self):
        self.add("cape")
        for data in (b"", b"{", b"[]", b'{"range":NaN}', b'{"range":1e999}', b'{"extra":"\\ud800"}', b"\xff{}",
                     {"range": 129}, {"range": True}, {"forceArmor": 1}, {"entityCustomizations": []},
                     {"entityCustomizations": {"x": {"body": "cape"}}},
                     {"entityCustomizations": {"x": {"body": [""]}}},
                     {"entityCustomizations": {}, "version": 3},
                     b'{"extra":' + b"["*64 + b"]"*64 + b"}"):
            with self.subTest(data=str(data)[:60]):
                self.rejects("cloth config", self.config(data))
        with self.assertRaises(OSError):
            library.export(self.source, self.output, self.base / "absent.json")
        self.assertFalse(self.output.exists())

    def test_late_failures_leave_nothing(self):
        self.add("cape")
        before = sorted(p.name for p in self.base.iterdir())
        for error in (OSError("busy"), KeyboardInterrupt()):
            with mock.patch.object(Path, "rename", side_effect=error), self.assertRaises(type(error)):
                library.export(self.source, self.output)
            self.assertEqual(sorted(p.name for p in self.base.iterdir()), before)

    def test_command_line(self):
        self.add("cape")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            library.main([str(self.source), str(self.output)])
        self.assertIn("Staged 1 cloth pieces", out.getvalue())
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as stop:
            library.main([str(self.source), str(self.output)])
        self.assertEqual(stop.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
