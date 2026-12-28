"""Opt-in triangle decoding for a local, fully assembled Physics Pro 3LR pack."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path, PurePosixPath
from zipfile import ZIP_DEFLATED, ZipFile

PREFIX = b"FPP-tris-v2"
LIB = "shaders/lib/fpp_debris_faces.glsl"
STAGES = ("vsh", "fsh")
PAIRS = ("gbuffers_textured", "gbuffers_textured_lit")


def supported(comment):
    comment = comment.removeprefix(b"FPP-liquid")
    if comment.startswith(b"FPP-layeredFPP-ripples"):
        comment = comment.removeprefix(b"FPP-layered")
    ripples = comment.startswith(b"FPP-ripples")
    comment = comment.removeprefix(b"FPP-ripples")
    if ripples and comment.startswith(b"FPP-wind") and comment.endswith(b"fABsPhysicsPro/Bliss-fft-v1"):
        comment = comment.removeprefix(b"FPP-wind").removeprefix(b"FPP-sync").removeprefix(b"FPP-holdFPP-tune1").removeprefix(b"FPP-hold")
    return any(comment.endswith(sig) and len(comment) == len(sig)+size for sig, size in
               ((b"fABsPhysicsPro/Bliss-depth-v2", 8), (b"fABsPhysicsPro/Bliss-fft-v1", 16)))


def once(text, key, replacement):
    if text.count(key) != 1:
        raise ValueError("Unsupported 3LR particle layout at "+key)
    return text.replace(key, replacement)


def adapt(src):
    names = src.namelist()
    folded = {name.casefold() for name in names}
    additions = {LIB, *("shaders/dimensions/fpp_debris_particles."+ext for ext in STAGES)}
    if (not supported(src.comment) or len(folded) != len(names) or additions & folded or
            any(PurePosixPath(name).is_absolute() or ".." in PurePosixPath(name).parts or
                "\\" in name or ":" in name for name in names) or
            any(i.flag_bits & 1 for i in src.infolist())):
        raise ValueError("Expected an unmodified Physics Pro 3LR export without debris")
    changed = {LIB: (Path(__file__).resolve().parents[1]/"shaders/debris_faces.glsl").read_bytes()}

    def read(path):
        if path not in names:
            raise ValueError("Missing "+path)
        return src.read(path).decode("utf-8")

    for ext in STAGES:
        original = "/dimensions/all_particles."+ext
        copy = "/dimensions/fpp_debris_particles."+ext
        text = read("shaders"+original)
        if "fppDebris" in text or "FPP_DEBRIS" in text:
            raise ValueError("Already patched particle shader")
        main = "void main() {"
        header = '#include "/lib/fpp_debris_faces.glsl"\n'
        if ext == "vsh":
            key = "lmtexcoord.xy = (gl_MultiTexCoord0).xy;"
            text = once(text, key, key+"\n    fppDecodeDebris(lmtexcoord.xy);")
            text = once(text, "color = gl_Color;", "color = fppDebrisColor;")
            text = once(text, main, "#define FPP_DEBRIS_VERTEX\n"+header+main)
        else:
            text = once(text, main, header+main+"\n    fppClipDebris();")
        changed["shaders"+copy] = text
        for pair in PAIRS:
            path = "shaders/world0/"+pair+"."+ext
            wrapper = read(path)
            if "#define OVERWORLD_SHADER" not in wrapper or "#define PARTICLES" not in wrapper:
                raise ValueError("Unexpected particle entry point")
            changed[path] = once(wrapper, '#include "'+original+'"', '#include "'+copy+'"')
    return changed


def export(source, destination):
    source, destination = Path(source), Path(destination)
    if destination.exists() or destination.suffix.lower() != ".zip" or source.resolve() == destination.resolve():
        raise ValueError("Choose a new output ZIP")
    buf = BytesIO()
    with ZipFile(source) as src:
        changed = adapt(src)
        with ZipFile(buf, "w", compression=ZIP_DEFLATED) as out:
            out.comment = PREFIX+src.comment
            for name in src.namelist():
                out.writestr(name, changed.pop(name) if name in changed else src.read(name))
            for name, value in changed.items():
                out.writestr(name, value)
    raw = buf.getvalue()
    destination.parent.mkdir(parents=True, exist_ok=True)
    with destination.open("xb") as stream:
        stream.write(raw)
    return sha256(raw).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    print(export(**vars(parser.parse_args())))
