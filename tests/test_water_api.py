"""Exercise a shader-author integration through the complete library exporter."""
from pathlib import Path
import json
import sys
import unittest
from tempfile import TemporaryDirectory
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import prepare_water
import shader_cache as cache
import water_api as api

HEAD = """#version 400 compatibility
uniform vec3 cameraPosition;
#define FPP_WATER_API 1
#include "/lib/fpp_water_v1.glsl"
"""
VERT = HEAD + """void main() {
    vec3 offset = fppWaterOffset(gl_Vertex.xyz + cameraPosition, true, gl_Color.a);
    gl_Position = gl_ModelViewProjectionMatrix * (gl_Vertex + vec4(offset, 0.0));
}
"""
FRAG = HEAD + """void main() {
    vec4 surface = fppWaterSurface(vec3(0.0, 1.0, 0.0));
    gl_FragColor = vec4(surface.xyz * 0.5 + 0.5 + surface.w, 1.0);
}
"""
STUB = """vec3 fppWaterOffset(vec3 p, bool water, float a) { return vec3(0.0); }
vec4 fppWaterSurface(vec3 normal) { return vec4(normal, 0.0); }
"""


def pack(path, vertex=VERT, fragment=FRAG, extra=None):
    with ZipFile(path, "x") as archive:
        archive.writestr(api.ENTRY+"vsh", vertex)
        archive.writestr(api.ENTRY+"fsh", fragment)
        archive.writestr("shaders"+api.STUB, STUB)
        archive.writestr("shaders/shaders.properties", "# water integration\n")
        for name, value in (extra or {}).items():
            archive.writestr(name, value)


class WaterApi(unittest.TestCase):
    def setUp(self):
        self.scratch = TemporaryDirectory()
        self.addCleanup(self.scratch.cleanup)
        self.packs = Path(self.scratch.name)/"packs"
        self.packs.mkdir()
        self.source = self.packs/"custom.zip"
        self.cfg = cache.Settings(mode="fft", origin=(610, -3540))

    def test_author_layout_and_update(self):
        pack(self.source)
        before = self.source.read_bytes()
        update = self.packs/"another-version.zip"
        pack(update, fragment=FRAG.replace("0.5", "0.25"))
        output = self.packs.parent/"library"
        self.assertEqual(prepare_water.prepare(self.packs, output, self.cfg),
                         [(update.name, api.API), (self.source.name, api.API)])
        index = json.loads((output/"index.json").read_bytes())
        self.assertEqual(len(set(index["profiles"].values())), 2)
        for file in (self.source, update):
            item = cache.prepare(file, self.cfg)
            self.assertEqual(item["status"], "hit")
            digest = index["profiles"][item["source_sha256"]]
            with ZipFile(output/(digest+".zip")) as z:
                self.assertEqual(z.read("shaders"+api.STUB), STUB.encode())
                self.assertIn(b"fppFftNormal", z.read("shaders"+api.BRIDGE))
                self.assertIn(b"vec2(610.0, -3540.0)", z.read(api.ENTRY+"vsh"))
                if file == update:
                    self.assertIn(b"0.25", z.read(api.ENTRY+"fsh"))
            self.assertEqual(cache.prepare(output/(digest+".zip"), self.cfg)["status"], "fallback")
        self.assertEqual(before, self.source.read_bytes())
        self.assertEqual(cache.prepare(self.source)["status"], "fallback")

    def test_bad_pack_does_not_break_another_shader(self):
        pack(self.source)
        conflict = self.packs/"reserved.zip"
        pack(conflict, extra={"shaders/lib/fpp_fft_water.glsl": "// another extension"})
        before = conflict.read_bytes()
        output = self.packs.parent/"isolated"
        self.assertEqual(prepare_water.prepare(self.packs, output, self.cfg), [
            (self.source.name, api.API), (conflict.name, "incompatible water API pack")])
        self.assertEqual(len(json.loads((output/"index.json").read_bytes())["profiles"]), 1)
        self.assertEqual(before, conflict.read_bytes())

    def test_conflicts_and_ambiguous_opt_in(self):
        for n, change in enumerate([
                dict(vertex=VERT.replace("API 1", "API 2")),
                dict(vertex=VERT.replace("400 compatibility", "120")),
                dict(fragment=FRAG.replace("uniform vec3 cameraPosition;", "")),
                dict(fragment=FRAG.replace("400 compatibility", "450 core")),
                dict(fragment=FRAG.replace("fppWaterSurface", "other")),
                dict(fragment=FRAG.replace("#include", "// #include")),
                dict(vertex=VERT.replace(api.INCLUDE, "#if 0\n"+api.INCLUDE+"\n#endif")),
                dict(vertex=VERT+api.INCLUDE),
                dict(extra={"shaders/world0/deferred6.csh":"void main() {}"}),
                dict(extra={"shaders/world0/other.fsh":"uniform sampler2D colortex22;"}),
                dict(extra={"shaders"+api.BRIDGE:"// reserved"}),
                dict(extra={api.ENTRY+"gsh":"void main(){}"})]):
            with self.subTest(n=n):
                path = self.packs/f"unknown-{n}.zip"
                pack(path, **change)
                self.assertEqual(cache.prepare(path, self.cfg)["status"], "fallback")


if __name__ == "__main__":
    unittest.main()
