"""Fix cloud ray clipping in a local Bliss 3LR pack. Preserve the original ZIP."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path, PurePosixPath
import re
from zipfile import ZIP_DEFLATED, ZipFile

PASS = "shaders/dimensions/composite2.fsh"
CLOUD = "shaders/lib/volumetricClouds.glsl"
DIGESTS = {
    PASS: "51622f84aa86b44ae7c21748acac3914638f80353c5af62ee89bf13d6c7dcc0f",
    CLOUD: "d3eb6b341df2738140df080a59875e486d0698caf00d92e17cef16e3466c84d5",
}


def adapt(src):
    """Return the two modified entries. Only the exact supplied 3LR layout is supported."""
    names = src.namelist()
    if (len({name.casefold() for name in names}) != len(names) or
            any(PurePosixPath(name).is_absolute() or ".." in PurePosixPath(name).parts or
                "\\" in name or ":" in name for name in names) or
            any(entry.flag_bits & 1 for entry in src.infolist())):
        raise ValueError("Unsupported ZIP layout")
    changed = {}
    for path, digest in DIGESTS.items():
        if path not in names or src.getinfo(path).file_size > 65536:
            raise ValueError("Missing or incompatible 3LR shader")
        raw = src.read(path).replace(b"\r\n", b"\n")
        if sha256(raw).hexdigest() != digest:
            raise ValueError("Expected unpatched 3LR cloud stage")
        changed[path] = raw
    # Both branches reconstruct a finite view-space point even for clear depth.
    # The Horizon branch can still contain opaque terrain beyond the base range.
    header = b'#include "/lib/volumetricClouds.glsl"'
    marker = b"vec4 VolumetricClouds"
    stage = changed[PASS]
    if stage.count(header) != 1 or stage.count(marker) != 2:
        raise ValueError("Unsupported 3LR cloud entry points")
    stage = stage.replace(header, b"#define FPP_CLOUD_BACKGROUND\nbool fppCloudSky=false;\n"+header)
    before, middle, end = stage.split(marker)
    changed[PASS] = (before + b"fppCloudSky=(z0>=1.0 && DH_z0>=1.0);\n        " + marker +
                     middle + b"fppCloudSky=(z0>=1.0);\n        " + marker + end)
    # Match the existing unlimited distance for sky only. Other callers
    # such as reflections keep the original finite intersection policy.
    changed[CLOUD], count = re.subn(
        rb"float lViewPosM\s*=[^;\n]+;",
        lambda m: m[0]+b"\n#ifdef FPP_CLOUD_BACKGROUND\n    if(fppCloudSky) lViewPosM=1.0e8;\n#endif\n",
        changed[CLOUD])
    if count != 2:
        raise ValueError("Unsupported 3LR ray limits")
    return changed


def export(source, destination):
    source, destination = Path(source), Path(destination)
    if destination.exists() or destination.suffix.lower() != ".zip" or source.resolve() == destination.resolve():
        raise ValueError("Choose a new output ZIP")
    buf = BytesIO()
    with ZipFile(source) as src:
        changed = adapt(src)
        with ZipFile(buf, "w", compression=ZIP_DEFLATED) as out:
            out.comment = src.comment
            for name in src.namelist():
                out.writestr(name, changed[name] if name in changed else src.read(name))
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
