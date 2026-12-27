"""Export local v190b projectile meshes and colors for private use only.

The output includes the original mod's geometry and colors. Never distribute it.
"""
import argparse
import hashlib
import struct
import zipfile
from pathlib import Path

if __package__:
    from .export_item_masks import frame_zero
else:
    from export_item_masks import frame_zero


KINDS = ("snowball", "egg", "enderpearl")
MODELS = ("voxel", "round")
DIGEST = "0f883d40750d3eae8a89abe15299e193357b20bfa53b9a26e0290fd7a443a751"
VERTEX = struct.Struct("<8f")


def read_sources(jar):
    paths = [f"assets/physicsmod/textures/items/{key}.png" for key in KINDS]
    paths += [f"assets/physicsmod/models/{key}/{key}_{model}{suffix}.obj"
              for key in KINDS for model in MODELS for suffix in ("", "_fractured")]
    content = {}
    with zipfile.ZipFile(jar) as archive:
        if len(set(archive.namelist())) != len(archive.infolist()):
            raise ValueError("duplicate entries")
        digest = hashlib.sha256()
        for path in sorted(paths):
            info = archive.getinfo(path)
            if info.file_size > 2**20:
                raise ValueError("unexpected asset size")
            content[path] = archive.read(info)
            digest.update(content[path])
    if digest.hexdigest() != DIGEST:
        raise ValueError("expected the supplied v190b 26.4 Fabric or Forge projectile assets")
    return content


def pair_voxel_faces(tris):
    # Each voxel OBJ contains first halves for six sides, then second halves.
    if len(tris) != 12:
        raise ValueError("unexpected voxel layout")
    for left, right in zip(tris[:6], tris[6:]):
        common = {v[:3] for v in left} & {v[:3] for v in right}
        if len(common) != 2:
            raise ValueError("unpaired voxel faces")
        i = next(i for i in range(3) if left[i][:3] not in common)
        j = next(j for j in range(3) if right[j][:3] not in common)
        a, b, c = left[i-1], left[i], left[(i+1) % 3]
        if a != right[(j+1) % 3] or c != right[j-1]:
            raise ValueError("incompatible face seam")
        yield a, b, c
        yield a, c, right[j]


def parts(data, voxel_shards):
    positions, uvs, normals, groups = [], [], [], []
    for line in data.decode("ascii").splitlines():
        words = line.split()
        if not words:
            continue
        field, *args = words
        if field == "o":
            groups.append([])
        elif field in ("v", "vt", "vn"):
            store = {"v": positions, "vt": uvs, "vn": normals}[field]
            store.append(tuple(map(float, args)))
        elif field == "f":
            vertices = []
            for descriptor in args:
                p, t, n = map(int, descriptor.split("/"))
                vertices.append(positions[p-1] + normals[n-1] + uvs[t-1])
            groups[-1].append(tuple(vertices[:3]))
            if len(vertices) == 4:
                groups[-1].append((vertices[0], vertices[2], vertices[3]))
    for faces in groups:
        if not faces:  # One line-only object in the round pearl.
            continue
        yield list(pair_voxel_faces(faces)) if voxel_shards else faces


def encode(jar):
    source = read_sources(jar)
    binary = bytearray(b"FPPPRJ01")
    for key in KINDS:
        frame = frame_zero(source[f"assets/physicsmod/textures/items/{key}.png"], {})
        if (frame["width"], frame["height"]) != (16, 16) or min(frame["alpha"]) != 255:
            raise ValueError("unexpected texture dimensions or transparency")
        binary += struct.pack("<256I", *frame["rgb"])
        for model in MODELS:
            for suffix in ("", "_fractured"):
                data = source[f"assets/physicsmod/models/{key}/{key}_{model}{suffix}.obj"]
                meshes = list(parts(data, model == "voxel" and bool(suffix)))
                binary += struct.pack("<I", len(meshes))
                for mesh in meshes:
                    binary += struct.pack("<I", len(mesh))
                    for triangle in mesh:
                        for vertex in triangle:
                            binary += VERTEX.pack(*vertex)
    return binary


def export(jar, destination):
    out = Path(destination)
    if out.suffix.lower() != ".bin":
        raise ValueError("destination must be a new .bin file")
    data = encode(jar)
    with out.open("xb") as stream:
        stream.write(data)
    return len(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jar", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        size = export(args.jar, args.destination)
    except (OSError, KeyError, ValueError, zipfile.BadZipFile) as error:
        parser.error(str(error) or "malformed archive")
    print(f"Exported {size} bytes. Keep these assets private.")
