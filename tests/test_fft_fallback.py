"""Offline validation of the eight generated four-texel FFT shader archives."""
import argparse
import posixpath
import re
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import export_fft as fft
import export_makeup
import fft_fallback
import replay_water


def expand(z, name, parents=()):
    if name in parents or len(parents) >= 80:
        raise ValueError("Recursive include " + name)

    def include(m):
        ref = m[1]
        directory = "shaders" if ref.startswith("/") else posixpath.dirname(name)
        path = posixpath.normpath(directory + "/" + ref.lstrip("/"))
        return expand(z, path, parents+(name,)) + "\n"

    return re.sub(r'^[ \t]*#\s*include\s*["<]([^">]+)[">].*$', include,
                  z.read(name).decode("utf-8-sig").replace("\r", ""), flags=re.M)


def desktop(source, stage):
    # Model the host's compatibility aliases solely for the offscreen compiler.
    if source.startswith("#version 120\n"):
        source = source.replace("#version 120\n", """#version 430 compatibility
#define texelFetch2D texelFetch
#define texture2DGradARB textureGrad
""", 1).replace("flat varying", "flat out" if stage == "vsh" else "flat in")
    return source.replace("\n", """
#define MC_VERSION 12111
#define MC_GL_VENDOR_NVIDIA
#define MC_OS_WINDOWS
#define MC_RENDER_QUALITY 1.0
#define MC_SHADOW_QUALITY 1.0
#define MC_RENDER_STAGE_WORLD_BORDER 16
#define MC_HAND_DEPTH 0.125
#define IS_IRIS
#define IRIS_VERSION 11000
""", 1)


def check(path, original=None, gpu=None):
    with ZipFile(path) as pack:
        assert pack.testzip() is None and pack.comment.endswith(fft.SIGNATURE)
        keys = pack.namelist()
        assert len(keys) == len(set(keys))
        _, _, heading, side = struct.unpack("<iifI", pack.comment[-16-len(fft.SIGNATURE):-len(fft.SIGNATURE)])
        paired = path.name.startswith("MakeUp") and "shaders/deferred4.fsh" in keys
        mirrored = {}
        if paired:
            mirrored = export_makeup.arke_water_entries({
                k: pack.read(k) for k in keys if k.startswith("shaders/world0/")})
            assert all(pack.read(k) == value for k, value in mirrored.items())
            assert b"if(fppWater)" in pack.read(export_makeup.PRIVATE_VERTEX)
        clock, = [k for k in keys if k not in mirrored and k.endswith(".fsh") and b"#define FPP_TUNABLE" in pack.read(k)]
        clock_source = fft.expand("clock.fsh", side, heading, tunable=True).replace(
            "#version 400 compatibility", "#version 400 compatibility\n#define FPP_SYNC")
        if pack.comment.startswith(replay_water.TAG):
            anchor = "    bool prepaid=fract(t.x)>0.25;"
            clock_source = clock_source.replace(anchor, replay_water.CLOCK + anchor).replace(
                "stamp.z>=0.0 && age>=0.0", "stamp.z>=0.0 && stamp.z<2.0 && age>=0.0")
            assert b"tag.a>=252.0 && tag.a<=255.0" in pack.read("shaders/lib/fpp_ripple_receive.glsl")
            assert any(b"history==3.0 ? old" in pack.read(k) for k in keys if k.endswith(".csh"))
        assert clock_source.encode() == pack.read(clock)
        assert "motion=vec4(1.0,1.0,1.0,751.0);" in clock_source
        assert "foam=vec4(0.8,0.5,0.0,752.0);" in clock_source
        assert "climate=vec4(0.0,0.75,0.25,753.0);" in clock_source
        assert "hold ? 620.0 : 619.0" in clock_source
        assert "size.buffer.colortex22 = 4 1" in pack.read(fft.PROPS).decode()
        if path.name.startswith("Derivative"):
            settings = pack.read("shaders/Settings.glsl").decode()
            assert re.search(r"^//#define RAIN_SPLASH_EFFECT ", settings, re.M)
            assert re.search(rb"screen\.SurfaceMisc\s*=.*RAIN_SPLASH_EFFECT", pack.read(fft.PROPS))
        if original:
            with ZipFile(original / path.name) as before:
                assert before.comment == pack.comment and set(before.namelist()) | set(mirrored) == set(keys)
                terrain = {}
                if path.name.startswith("MakeUp"):
                    terrain = export_makeup.separate_ao(
                        {export_makeup.SOLID_VERTEX: before.read(export_makeup.SOLID_VERTEX).decode()},
                        before.read(fft.PROPS).decode())
                    assert all(pack.read(k) == v.encode() for k, v in terrain.items())
                for k in before.namelist():
                    if k in mirrored or k in terrain or k in (clock, fft.WATER) or before.read(k) == pack.read(k):
                        continue
                    expected = fft_fallback.adapter(k, before.read(k).decode())
                    if paired and k == export_makeup.PRIVATE_VERTEX:
                        expected = export_makeup.native_water(expected)
                        if b"vec4 floorView=" in pack.read(k):
                            expected = export_makeup.measured_depth(expected)
                    if paired and k == export_makeup.PRIVATE_FRAGMENT and b"fppWaveSurface" in pack.read(k):
                        expected = export_makeup.fft_reflections(expected)
                    assert expected.encode() == pack.read(k), k

        water = "shaders/world0/gbuffers_water." if "shaders/world0/gbuffers_water.vsh" in keys else "shaders/gbuffers_water."
        vert = expand(pack, water+"vsh")
        frag = expand(pack, water+"fsh")
        assert vert.count("fppUnmarkedSource(") >= 2
        assert "clearance>=0.0 && clearance<=32.0" in vert
        assert "flags.w==752.0 && flags.z==1.0" in vert
        assert "if(weight<=0.0 || state.w!=619.0)" in vert
        assert "crest=normalsOnly ? 0.0" in frag
        if not path.name.startswith("Bliss"):
            assert "fppDepth<=-0.999" in frag
        row, = [k for k in keys if k not in mirrored and k.endswith(".csh") and b"#define FPP_ROW 1" in pack.read(k)]
        assert b"if(clockState.w!=619.0) return;" in pack.read(row)
        if gpu:
            prefix, index = re.fullmatch(r"(.*deferred)(\d+)\.csh", row).groups()
            with TemporaryDirectory(dir=gpu.resolve().parent) as tmp:
                work = Path(tmp)
                for stage, code in (("vsh", vert), ("fsh", frag)):
                    (work/("water."+stage)).write_bytes(desktop(code, stage).encode())
                    (work/("clock."+stage)).write_bytes(pack.read(clock[:-3]+stage))
                for offset, suffix, name in ((0, "", "rows"), (1, "", "columns"), (2, "", "surface"),
                                              (2, "_a", "mip-a"), (2, "_b", "mip-b")):
                    shader = prefix+str(int(index)+offset)+suffix+".csh"
                    (work/(name+".csh")).write_bytes(pack.read(shader))
                material = {"Bliss": 8, "Complementary": 32000, "Derivative": 10017,
                            "MakeUp": 10008, "Photon": 10001, "Solas": 10001, "Spooklementary": 32000}
                subprocess.run([gpu.resolve(), work, str(side), str(heading),
                                str(material[path.name.split("_")[0]])], check=True)
    print(path.name, "passed", flush=True)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("packs", type=Path)
    cli.add_argument("--original", type=Path)
    cli.add_argument("--gpu", type=Path, help="Executable built from tests/fft-gpu.cpp")
    args = cli.parse_args()
    packs = sorted(args.packs.glob("*_3LR_Physics_Pro.zip"))
    if len(packs) != 8:
        raise ValueError("Expected eight distinct 3LR packs")
    for path in packs:
        check(path, args.original, args.gpu)
