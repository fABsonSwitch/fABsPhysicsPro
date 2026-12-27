"""In-memory shader pack fixtures. Optional --bliss, --bliss-3lr, --complementary and --fft read local ZIPs."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import struct
import sys
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import shader_profile as profile

ROOT = "shaders/world0/"
VS, FS = (ROOT+"gbuffers_water."+s for s in ("vsh", "fsh"))
CALL_V = "void main() { vec4 p = physics_oceanVertex ( pos ); }"
CALL_F = "void main() { value = physics_oceanFragment (); }"
EMPTY = "void main() {}"


def fixture(entries, comment=b""):
    stream = BytesIO()
    with ZipFile(stream, "w") as pack:
        pack.comment = comment
        for path, text in entries.items():
            pack.writestr(path, text)
    stream.seek(0)
    return stream


class TestProfile(unittest.TestCase):
    def inspect(self, files, comment=b""):
        stream = fixture(files, comment)
        before = stream.getvalue()
        result = profile.inspect_pack(stream)
        self.assertEqual(stream.getvalue(), before)
        self.assertIsNone(result["exporter_candidate"])
        self.assertEqual(result["effect_support"], "unverified")
        return result

    def test_java_family(self):
        for label, expected in (
                ("// Complementary Shaders by EminGT //", "complementary-reimagined"),
                ("// Complementary Shaders by EminGT", "complementary"),
                ("// Complementary Reimagined by EminGT", "complementary-reimagined"),
                ("// complementary reimagined by emingt", "unknown")):
            result = self.inspect({VS: label+"\n"+EMPTY, FS: EMPTY})
            self.assertEqual(result["family"], expected)
            self.assertFalse(result["java_api_calls"])

    def test_v3_guarded_shared_include(self):
        code = """
#ifdef VERTEX_SHADER
#ifdef PHYSICS_OCEAN_V3
""" + CALL_V + """
#endif
#endif
#if defined(FRAGMENT_SHADER)
#ifdef PHYSICS_OCEAN_V3
""" + CALL_F + """
#endif
#endif
"""
        result = self.inspect({VS: '#define VERTEX_SHADER\n#include "/lib/water.glsl"',
                               FS: '#define FRAGMENT_SHADER\n#include "/lib/water.glsl"',
                               "shaders/lib/water.glsl": '#include "inner.glsl"',
                               "shaders/lib/inner.glsl": code})
        self.assertEqual(result["issues"], [])
        self.assertTrue(result["java_api_calls"])
        for path, name in ((VS, "vertex"), (FS, "fragment")):
            stage = result["overworld"][path[len(ROOT):]]
            self.assertEqual(stage["calls"], [name])
            self.assertTrue(stage["v3_marker"])
            self.assertFalse(stage["conditional"])

    def test_false_positives(self):
        source = """
/* PHYSICS_OCEAN_V3
physics_oceanVertex(x); */
// physics_oceanFragment();
void main(){ myphysics_oceanVertex(p); physics_oceanVertexExtra(p); }
#if 0
physics_oceanVertex(p);
#endif
"""
        result = self.inspect({VS:source, FS:EMPTY, "shaders/other.glsl": CALL_F})
        self.assertFalse(result["java_api_calls"])
        self.assertFalse(result["overworld"]["gbuffers_water.vsh"]["v3_marker"])
        result = self.inspect({VS:"#ifdef PHYSICS_OCEAN_V3\n#endif\n"+EMPTY, FS:EMPTY})
        self.assertFalse(result["java_api_calls"])
        self.assertTrue(result["overworld"]["gbuffers_water.vsh"]["v3_marker"])
        result = self.inspect({VS:"vec4 physics_oceanVertex(vec4 p);\n"+EMPTY, FS:EMPTY})
        self.assertFalse(result["java_api_calls"])
        self.assertIn("api-declaration",result["issues"])

    def test_v190b_stage_policy(self):
        self.assertEqual(self.inspect({VS:CALL_V, FS:EMPTY})["issues"], [])
        self.assertIn("fragment-without-vertex", self.inspect({VS:EMPTY, FS:CALL_F})["issues"])
        self.assertIn("invalid-api-stage", self.inspect({VS:CALL_F, FS:EMPTY})["issues"])
        result = self.inspect({VS:CALL_V, FS:CALL_F, ROOT+"gbuffers_water.gsh":CALL_V})
        self.assertIn("invalid-api-stage", result["issues"])
        partial = self.inspect({VS:CALL_V})
        self.assertIn("incomplete-water-program", partial["issues"])
        conditional = self.inspect({VS:"#ifdef CUSTOM\n"+CALL_V+"\n#endif", FS:EMPTY})
        self.assertTrue(conditional["overworld"]["gbuffers_water.vsh"]["conditional"])

    def test_shadow_fallback(self):
        files = {VS:EMPTY, FS:EMPTY, ROOT+"shadow_water.vsh":CALL_V, ROOT+"shadow_water.fsh":CALL_F}
        self.assertTrue(self.inspect(files)["java_api_calls"])
        files[ROOT+"shadow.vsh"] = EMPTY
        self.assertTrue(self.inspect(files)["java_api_calls"])
        files[ROOT+"shadow.fsh"] = EMPTY
        self.assertFalse(self.inspect(files)["java_api_calls"])

    def test_ambiguous_and_unknown(self):
        self.assertEqual(self.inspect({VS:"// Bliss 2.1.2\n"+EMPTY, FS:EMPTY})["family"], "unknown")
        result = self.inspect({VS:"// Complementary Shaders by EminGT\n"+EMPTY,
                               FS:"// Complementary Reimagined by EminGT\n"+EMPTY})
        self.assertEqual(result["family"],"ambiguous")
        self.assertIn("unresolved-include", self.inspect({VS:'#include "/missing.glsl"', FS:EMPTY})["issues"])
        result = self.inspect({VS:'#include "/dimensions/all_translucent.vsh"',
                               FS:'#include "/dimensions/all_translucent.fsh"'})
        self.assertIn("unverified-bliss-layout",result["issues"])
        for path in (VS.upper(), "../bad", "/bad", "pack/"+FS):
            with self.assertRaises(ValueError):
                self.inspect({VS:EMPTY, FS:EMPTY, path:EMPTY})
        # Windows ZipFile.writestr normalizes backslashes while writing.
        raw = fixture({"shaders/bad":EMPTY}).getvalue()
        with self.assertRaises(ValueError):
            profile.inspect_pack(BytesIO(raw.replace(b"shaders/bad",b"shaders\\bad")))

    def test_export_metadata(self):
        classic = struct.pack("<ii", -8, 73) + b"fABsPhysicsPro/Bliss-depth-v2"
        spectral = b"fABsPhysicsPro/Bliss-fft-v1"
        payload = struct.pack("<iifI", -8, 73, 359.5, 128) + spectral
        full = b"FPP-tris-v2FPP-liquidFPP-layeredFPP-ripplesFPP-wind"+payload
        for comment, expected in ((classic,"classic"),(payload,"fft"),(full,"fft"),
                                  (b"FPP-wind"+payload,"invalid"),(spectral,"invalid"),
                                  (struct.pack("<iifI",0,0,360,64)+spectral,"invalid"),
                                  (struct.pack("<iifI",0,0,90,512)+spectral,"invalid"),
                                  (struct.pack("<iifI",30000001,0,90,64)+spectral,"invalid")):
            result = self.inspect({VS:EMPTY,FS:EMPTY},comment)
            self.assertEqual(result["export_tag"], expected)
            self.assertEqual(result["family"],"ambiguous")
        files = {ROOT+"deferred4.fsh": EMPTY}
        for path, suffix in ((VS,"vsh"),(FS,"fsh")):
            files[path] = '#define FPP_CLASSIC_SURFACE\n#include "/dimensions/all_translucent.'+suffix+'"'
            files["shaders/dimensions/all_translucent."+suffix] = EMPTY
        self.assertEqual(self.inspect(files,classic)["family"], "bliss-adapted-layout")
        self.assertEqual(self.inspect(files,payload)["family"], "ambiguous")


def local(path, expected, api, candidate):
    with Path(path).open("rb") as stream:
        before = sha256(stream.read()).digest()
        stream.seek(0)
        result = profile.inspect_pack(stream)
        stream.seek(0)
        assert before == sha256(stream.read()).digest()
    assert result["family"] == expected and not result["issues"]
    assert result["java_api_calls"] == api and result["effect_support"]=="unverified"
    assert bool(result["exporter_candidate"]) == candidate
    print("Verified source evidence and unchanged archive for",expected)


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("bliss","bliss-3lr","complementary","fft"):
        parser.add_argument("--"+flag,type=Path)
    args = parser.parse_args()
    unittest.main(argv=[sys.argv[0]],exit=False).result.wasSuccessful() or sys.exit(1)
    if args.bliss:
        local(args.bliss,"bliss-2.1.2",False,True)
    if args.bliss_3lr:
        local(args.bliss_3lr,"bliss-2.1.2-3lr",False,True)
    if args.complementary:
        actual = profile.inspect_pack(args.complementary)
        verified = actual["family"] in profile.COMPLEMENTARY.values()
        local(args.complementary,actual["family"] if verified else "complementary-reimagined",True,verified)
    if args.fft:
        local(args.fft,"bliss-adapted-layout",False,False)
