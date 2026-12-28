"""Check generated FFT archives. Optional --gpu points to the local offscreen test executable."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import export_fft as fft


def run_gpu(exe, folder, z, first, size, heading):
    for i, name in enumerate(("rows.csh", "columns.csh", "surface.csh")):
        (folder / name).write_bytes(z.read(f"shaders/world0/deferred{first+i}.csh"))
    for suffix in ("a", "b"):
        (folder / f"mip-{suffix}.csh").write_bytes(z.read(f"shaders/world0/deferred{first+2}_{suffix}.csh"))
    (folder / "clock.fsh").write_bytes(z.read("shaders/world0/deferred4.fsh"))
    (folder / "clock.vsh").write_bytes(z.read("shaders/world0/deferred4.vsh"))
    common = """#version 430 compatibility
#define texelFetch2D texelFetch
uniform sampler2D colortex22;
uniform vec3 cameraPosition;
#define FPP_ORIGIN vec2(0.0)
"""
    water = z.read(fft.WATER).decode()
    foam = z.read(fft.MATERIAL).decode() if fft.MATERIAL in z.namelist() else ""
    vert = common + "#define FPP_FFT_VERTEX\n" + water + """
void main() {
    fppFftPoint=gl_Vertex.xz;
    gl_Position=gl_Vertex+vec4(fppFftVertex(fppFftPoint,0.9),0);
}
"""
    frag = common + water + foam + """
void main() {
    float crest;
    vec3 normal=fppFftNormal(fppFftPoint,0.9,crest);
    gl_FragColor=vec4(normal,ALPHA);
}
""".replace("ALPHA", "fppFftCoverage(fppFftPoint,crest,0.9)" if foam else "crest")
    (folder / "water.vsh").write_text(vert, encoding="utf-8")
    (folder / "water.fsh").write_text(frag, encoding="utf-8")
    subprocess.run([str(exe.resolve()), str(folder), str(size), str(heading)], check=True)


def reject(fn):
    try:
        fn()
    except ValueError:
        return
    raise AssertionError("Expected invalid input to be rejected")


def check(source, jars, gpu):
    with TemporaryDirectory(dir=ROOT/"build") as work:
        folder = Path(work)
        for i, size in enumerate((64, 128, 256)):
            heading = (122., -37.25, 360.)[i]
            angle = fft.normalized(heading)
            dest = folder / f"check-{size}.zip"
            jar = jars[(i-1) % len(jars)] if i and jars else None
            origin = (913, -2201)
            digest = fft.export(source, dest, origin, heading, size, jar, 512 if i else None)
            assert digest == sha256(dest.read_bytes()).hexdigest()
            reject(lambda: fft.export(source, dest))
            with ZipFile(dest) as z, ZipFile(source) as src:
                marker = b"FPP-ripples" if i else b""
                assert z.comment == marker + struct.pack("<iifI", *origin, angle, size) + fft.SIGNATURE
                assert z.testzip() is None and len(z.namelist()) == len(set(z.namelist()))
                assert z.read(fft.ripples.FINAL) == src.read(fft.ripples.FINAL)
                props = z.read(fft.PROPS).decode()
                assert props.count("image.fppFft") == 5
                assert f"false false {size+2} {4*(size+2)}" in props
                assert ("image.fppRippleA" in props) == bool(i)
                if i:
                    deposit = z.read("shaders/world0/deferred5.csh")
                    assert b"sea.w==619.0" in deposit and b"sea.w==127.0" not in deposit
                    assert b"clamp((sea.z-2.5)/0.35" in deposit
                    assert b"return h;" in z.read("shaders/lib/fpp_ripple_water.glsl")
                first = 12 if i else 5
                for k in range(first, first+3):
                    assert b"@" not in z.read(f"shaders/world0/deferred{k}.csh")
                assert (fft.MATERIAL in z.namelist()) == bool(jar)
                vsh = z.read(fft.base.PROGRAM + "vsh").decode()
                fsh = z.read(fft.base.PROGRAM + "fsh").decode()
                assert vsh.count("mat3(gbufferModelView)*fppShift") == 2
                assert fsh.count("fppFftNormal(fppFftPoint") == 2
                assert fsh.count("fppRippleNormal(fppWorld") == (2 if i else 0)
                assert fsh.count("fppCoverage=fppFftCoverage") == (2 if jar else 0)
                for target in ("gl_FragData[0]", "gl_FragData[1]"):
                    assert fsh.count(f"{target}=mix({target},fppWhitecap,fppCoverage);") == (2 if jar else 0)
                assert fsh.count("vec4 fppWhitecap=vec4(fppFftLight,1.0);") == (2 if jar else 0)
                assert fsh.count("if(fppClock.w>=0.0)") == (2 if jar else 0)
                assert "fppSpectrum" not in vsh+fsh and "fppOpenWater" not in vsh+fsh
                assert "colortex23" in fsh and "fppDepth" in vsh
                if jar:
                    assert sha256(z.read("shaders/texture/fpp-fft-foam.png")).hexdigest() == fft.FOAM_HASH
                if gpu:
                    run_gpu(gpu, folder, z, first, size, angle)
        reject(lambda: fft.export(source, folder/"bad.zip", resolution=96))
        reject(lambda: fft.export(source, folder/"bad.zip", heading=float("nan")))
        reject(lambda: fft.export(source, folder/"bad.zip", origin=(1, 30000001)))
        reject(lambda: fft.export(dest, folder/"bad.zip"))
        reject(lambda: fft.export(source, folder/"bad.zip", wind=True))
        wind = folder/"wind.zip"
        fft.export(source, wind, resolution=128, ripple_size=512, wind=True)
        with ZipFile(wind) as z:
            assert z.comment.startswith(b"FPP-ripplesFPP-windFPP-syncFPP-holdFPP-tune1")
            assert b"tag.a==251.0" in z.read(fft.ripples.RECEIVE)
            assert b".w==619.0 && state.z" in z.read("shaders/lib/fpp_ripple_water.glsl")
            assert b"stamp.z<0.5" in z.read("shaders/world0/deferred4.fsh")
            assert b"RGBA32F FLOAT false false 5 1" in z.read(fft.PROPS)
            assert b"size.buffer.colortex22 = 4 1" in z.read(fft.PROPS)
            assert b"fppOceanPacket(oceanTag,oceanTile)" in z.read(fft.ripples.RECEIVE)
            assert b"motion.w!=751.0" in z.read("shaders/world0/deferred4.fsh")
            assert b"imageStore(fppWindSignal" in z.read(fft.ripples.RECEIVE)
            assert b"image.fppWindSignal" in z.read(fft.PROPS)
            assert sum(b"#define FPP_WIND" in z.read(n) for n in z.namelist() if n.endswith(".csh")) == 1
            if gpu:
                run_gpu(gpu, folder, z, 12, 128, 292.30054)
        assert not (folder/"bad.zip").exists()
    print("FFT archive, bindings, limits, signatures and preservation passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("jars", type=Path, nargs="*")
    parser.add_argument("--gpu", type=Path)
    check(**vars(parser.parse_args()))
