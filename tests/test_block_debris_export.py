"""Exercise the final private triangle stage with generated 3LR ZIPs."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"))
import export_debris as debris


def gpu(z, folder, exe):
    def expand(path, stack=()):
        if path in stack or len(stack) > 80:
            raise ValueError("Recursive include")

        def include(match):
            name = match[1]
            target = "shaders"+name if name.startswith("/") else (Path(path).parent/name).as_posix()
            return expand(target, stack+(path,))+"\n"

        return re.sub(r'^[ \t]*#include\s+"([^"]+)"', include,
                      z.read(path).decode().replace("\r", ""), flags=re.M)

    for pair in debris.PAIRS:
        for ext in debris.STAGES:
            name = pair+"."+ext
            code = expand("shaders/world0/"+name)
            # Unmodified 3LR uses flat varying and mixes 120/430 when only
            # ripples are enabled. A standalone WGL driver needs aliases that
            # would normally be supplied at shader translation time.
            if "#define varying " not in code:
                aliases = "#define varying "+("in" if ext == "fsh" else "out")+"\n"
                aliases += "#define texelFetch2D texelFetch\n"
                if ext == "fsh":
                    aliases += "#define texture2DGradARB textureGrad\n"
                code = code.replace("#version 120", "#version 430 compatibility", 1)
                code = code.replace("\n", "\n"+aliases, 1)
                print("WGL-only compatibility aliases for", name)
            (folder/name).write_text(code, encoding="utf-8")
    code = z.read(debris.LIB).decode()
    common = "#version 430 compatibility\n"
    (folder/"debris.vsh").write_text(common+"#define FPP_DEBRIS_VERTEX\n"+code+
        "\nvarying vec2 p; varying vec4 shade; void main(){p=gl_MultiTexCoord0.xy; fppDecodeDebris(p);"
        "shade=fppDebrisColor; gl_Position=gl_Vertex;}",
        encoding="utf-8")
    (folder/"debris.fsh").write_text(common+code+
        "\nvarying vec2 p; varying vec4 shade; void main(){fppClipDebris(); gl_FragColor=vec4(p,shade.b,shade.a);}",
        encoding="utf-8")
    subprocess.run([str(exe.resolve()), str(folder)], check=True)


def check(source, exe):
    for index in range(2048):
        value=index/2048.
        assert struct.unpack("<e", struct.pack("<e", value))[0] == value
        assert round(round(value*65535)/65535*2048) == index
    fft = bytes(16)+b"fABsPhysicsPro/Bliss-fft-v1"
    classic = bytes(8)+b"fABsPhysicsPro/Bliss-depth-v2"
    assert debris.supported(b"FPP-liquidFPP-layeredFPP-ripplesFPP-wind"+fft)
    assert not debris.supported(b"FPP-liquidFPP-wind"+fft)
    assert not debris.supported(b"FPP-ripplesFPP-wind"+classic)
    assert not debris.supported(debris.PREFIX+b"FPP-ripples"+fft)
    assert not debris.supported(b"FPP-tris-v1FPP-ripples"+fft)
    before = sha256(source.read_bytes()).digest()
    (ROOT/"build").mkdir(exist_ok=True)
    with TemporaryDirectory(dir=ROOT/"build") as tmp:
        folder = Path(tmp)
        output = folder/"processed.zip"
        digest = debris.export(source, output)
        wrappers = {"shaders/world0/"+p+"."+ext for p in debris.PAIRS for ext in debris.STAGES}
        with ZipFile(source) as src, ZipFile(output) as z:
            assert z.testzip() is None and z.comment == debris.PREFIX+src.comment
            assert set(z.namelist())-set(src.namelist()) == {debris.LIB,
                "shaders/dimensions/fpp_debris_particles.vsh", "shaders/dimensions/fpp_debris_particles.fsh"}
            for key in src.namelist():
                data = z.read(key)
                if key in wrappers:
                    assert data.count(b"fpp_debris_particles") == 1
                    data = data.replace(b"fpp_debris_particles", b"all_particles")
                assert src.read(key) == data, key
            for ext in debris.STAGES:
                data = z.read("shaders/dimensions/fpp_debris_particles."+ext)
                assert data.count(b"fpp_debris_faces.glsl") == 1
                data = data.replace(b'#include "/lib/fpp_debris_faces.glsl"\n', b'')
                data = data.replace(b"#define FPP_DEBRIS_VERTEX\n", b"")
                data = data.replace(b"\n    fppDecodeDebris(lmtexcoord.xy);", b"")
                data = data.replace(b"color = fppDebrisColor;", b"color = gl_Color;")
                data = data.replace(b"\n    fppClipDebris();", b"")
                assert data == src.read("shaders/dimensions/all_particles."+ext)
            if exe:
                gpu(z, folder, exe)
        for a, b in ((source, source), (source, output), (output, folder/"duplicate.zip")):
            try:
                debris.export(a, b)
            except ValueError:
                continue
            raise AssertionError("Failed to reject repeated export")
        assert not (folder/"duplicate.zip").exists()
        assert sha256(source.read_bytes()).digest() == before
        assert sha256(output.read_bytes()).hexdigest() == digest
        print(source.name, "archive checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packs", type=Path, nargs="+")
    parser.add_argument("--gpu", type=Path)
    args = parser.parse_args()
    for pack in args.packs:
        check(pack, args.gpu)
