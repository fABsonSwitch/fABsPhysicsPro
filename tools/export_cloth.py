"""Create a private cape pattern from a local Physics Pro v190b 26.4 JAR.

Do not redistribute the exported mesh. The player cape texture stays in the game.
"""
import argparse
import hashlib
from pathlib import Path
import struct
from xml.etree import ElementTree
import zipfile


ENTRY = "assets/physicsmod/cloth/default.dae"
DIGEST = "8b00a347ad833dc6c5db5532c5c13a0c38edfeeebaf6be4d32078da63584f51c"


def rows(values, count):
    return list(zip(*[iter(values)]*count, strict=True))


def encode(jar):
    with zipfile.ZipFile(jar) as archive:
        if archive.namelist().count(ENTRY) != 1 or archive.getinfo(ENTRY).file_size != 36674:
            raise ValueError("missing or unexpected v190b default cape")
        data = archive.read(ENTRY)
    if hashlib.sha256(data).hexdigest() != DIGEST:
        raise ValueError("expected the supplied 26.4 v190b default cape")
    # Parse only the pinned stock file after checking its digest.
    mesh = ElementTree.fromstring(data).find(".//{*}mesh")
    arrays = {}
    for node in mesh.findall("{*}source"):
        raw = node.find("{*}float_array").text.split()
        stride = int(node.find(".//{*}accessor").get("stride"))
        arrays["#" + node.get("id")] = rows(map(float, raw), stride)

    poly = mesh.find("{*}polylist")
    sources = {item.get("semantic"): item.get("source") for item in poly.findall("{*}input")}
    positions = arrays[mesh.find("{*}vertices/{*}input").get("source")]
    uv = arrays[sources["TEXCOORD"]]
    colors = arrays[sources["COLOR"]]
    indices = rows(map(int, poly.find("{*}p").text.split()), 4)
    faces = rows(indices, 4)
    controls = [None] * len(positions)
    for vertex, _, _, color in indices:
        controls[vertex] = colors[color][:2]
    if len(positions) != 187 or len(faces) != 160 or None in controls:
        raise ValueError("incomplete pattern")

    binary = bytearray(b"FPPCLT01")
    for point, control in zip(positions, controls):
        binary += struct.pack("<5f", *point, *control)
    for face in faces:
        for vertex, _, tex, _ in face:
            # PhysicsMod calls flipUVs() on the parsed (already float) input.
            s, t = uv[tex]
            binary += struct.pack("<Iff", vertex, s, 1.0-struct.unpack("<f", struct.pack("<f", t))[0])
    return binary


def export(jar, destination):
    output = Path(destination)
    if output.suffix.lower() != ".bin":
        raise ValueError("destination must be a new .bin file")
    data = encode(jar)
    with output.open("xb") as stream:
        stream.write(data)
    return len(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jar", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        size = export(args.jar, args.destination)
    except (OSError, ValueError, KeyError, zipfile.BadZipFile) as error:
        parser.error(str(error) or "unsupported input")
    print(f"Exported {size} bytes for private use. Do not distribute the mesh.")
