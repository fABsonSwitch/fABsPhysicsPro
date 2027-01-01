"""Regression checks for the Derivative 26.5 overlay and adapter archive."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import derivative_water as dw


SOURCE = """vec3 fppMaterial(inout vec4 base) {
    float coverage=fppFftCoverage(pos);
    base=mix(base,vec4(1.0),coverage);
}
vec3 normalData;
if (id == 17u) normalData=fppMaterial(albedo);
""" + dw.REFLECTION


class WaterTest(unittest.TestCase):
    def test_water_only(self):
        result = dw.patch_fragment(SOURCE)
        self.assertEqual(result.count("fppFftCoverage("), 1)
        self.assertIn("float fppCoverage = 0.0;", result)
        self.assertIn("if (id == 17u) normalData=fppMaterial(fppCoverage);", result)
        self.assertLess(result.index(dw.REFLECTION), result.index("if (fppCoverage > 0.0)"))
        self.assertNotIn("base=mix", result)
        self.assertIn("0.0), fppCoverage)", result)
        for text in [result, SOURCE * 2, SOURCE.replace(dw.REFLECTION, "")]:
            with self.assertRaises(ValueError):
                dw.patch_fragment(text)

    def test_archive(self):
        with TemporaryDirectory() as root:
            src, out = [Path(root) / name for name in ("src.zip", "out.zip")]
            with ZipFile(src, "w") as z:
                z.comment = b"adapter detection"
                z.writestr("shaders/world0/gbuffers_water.fsh", '#include "/program/Gbuffers/fpp_fsh.glsl"')
                z.writestr(dw.WATER, SOURCE)
                z.writestr("shaders/lib/fpp_fft_foam.glsl", b"unchanged")
            dw.patch_archive(src, out)
            with ZipFile(src) as a, ZipFile(out) as b:
                self.assertEqual(a.comment, b.comment)
                self.assertEqual(a.namelist(), b.namelist())
                self.assertEqual([k for k in a.namelist() if a.read(k) != b.read(k)], [dw.WATER])
            with self.assertRaises(FileExistsError):
                dw.patch_archive(src, out)


if __name__ == "__main__":
    unittest.main()
