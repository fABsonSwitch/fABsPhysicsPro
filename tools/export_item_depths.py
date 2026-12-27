"""Read vanilla 26.4 item definitions and emit only resolved GROUND Z extents."""
import argparse
import json
import math
import re
import struct
import zipfile
import zlib
from functools import lru_cache
from pathlib import Path

FORMAT = "fABsPhysicsPro/item-depths-v1"
ITEM = re.compile(r"assets/minecraft/items/([a-z0-9_.-]+)\.json")
RESOURCE = re.compile(r"(?:minecraft:)?([a-z0-9_.-]+(?:/[a-z0-9_.-]+)*)")
FLOAT = struct.Struct(">f")


class Unknown(ValueError):
    """The available model cannot establish a unique extent."""


def check(value):
    if not value:
        raise Unknown


def f32(value):
    return FLOAT.unpack(FLOAT.pack(value))[0]


def number(value):
    check(type(value) in (float, int) and math.isfinite(value) and abs(value) <= 1e6)
    return f32(value)


def vector(value):
    check(isinstance(value, list) and len(value) == 3)
    return tuple(map(number, value))


def resource(value):
    match = RESOURCE.fullmatch(value)
    check(match and not {".", ".."}.intersection(match[1].split("/")))
    return match[1]


def sprite_visible(data):
    """Nontransparent texels give generated sprites their outer side quads."""
    check(data.startswith(b"\x89PNG\r\n\x1a\n"))
    pos, compressed, alpha, header, palette = 8, bytearray(), b"", None, 0
    while pos + 12 <= len(data):
        size, tag = struct.unpack_from(">I4s", data, pos)
        pos += 8
        check(pos + size + 4 <= len(data))
        chunk = data[pos:pos + size]
        check(zlib.crc32(tag + chunk) == struct.unpack_from(">I", data, pos + size)[0])
        pos += size + 4
        if tag == b"IHDR":
            check(header is None and size == 13)
            header = struct.unpack(">IIBBBBB", chunk)
        elif tag == b"PLTE":
            check(size % 3 == 0 and 0 < size <= 768)
            palette = size // 3
        elif tag == b"tRNS":
            alpha = chunk
        elif tag == b"IDAT":
            compressed.extend(chunk)
        elif tag == b"IEND":
            break
    check(header and tag == b"IEND" and pos == len(data))
    w, h, bits, kind, method, filters, interlace = header
    check(not (method or filters or interlace) and w > 0 and h > 0 and w*h <= 512*512)
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[kind]
    check(bits == 8 or (kind == 3 and bits in (1, 2, 4)))
    check(kind != 3 or palette > 0)
    transparent = None
    if alpha and kind != 3:
        check(kind in (0, 2) and len(alpha) == channels*2)
        transparent = bytes(struct.unpack(">" + "H"*channels, alpha))
    stride = (w * bits * channels + 7) // 8
    limit = h * (1 + stride)
    decoder = zlib.decompressobj()
    raw = decoder.decompress(compressed, limit + 1)
    check(len(raw) == limit and decoder.eof and not decoder.unused_data)
    previous = bytes(stride)
    visible = False
    for offset in range(0, limit, stride + 1):
        mode = raw[offset]
        check(mode <= 4)
        row = bytearray(raw[offset+1:offset+1+stride])
        for x in range(stride):
            a = row[x-channels] if x >= channels else 0
            b = previous[x]
            c = previous[x-channels] if x >= channels else 0
            if mode == 4:
                p = a + b - c
                predictor = min((a, b, c), key=lambda v: abs(v-p))
            else:
                predictor = (0, a, b, (a+b)//2)[mode]
            row[x] = (row[x] + predictor) & 255
        if kind == 3:
            for x in range(w):
                index = (row[x*bits//8] >> (8-bits-(x*bits % 8))) & ((1 << bits)-1)
                check(index < palette)
                visible |= index >= len(alpha) or alpha[index] != 0
        elif kind in (4, 6):
            visible |= any(row[channels-1::channels])
        elif transparent is not None:
            visible |= any(row[j:j+channels] != transparent for j in range(0, stride, channels))
        else:
            visible = True
        previous = row
    return visible


def cuboid_bounds(elements):
    check(isinstance(elements, list) and 0 < len(elements) <= 512)
    zs = []
    for e in elements:
        check("rotation" not in e)
        a, b = vector(e["from"]), vector(e["to"])
        check(all(-16 <= c <= 32 for c in (*a, *b)))
        faces = e["faces"]
        check(isinstance(faces, dict))
        for side, face in faces.items():
            check(side in ("north", "south", "east", "west", "up", "down"))
            check(isinstance(face.get("texture"), str))
            if side != "south":
                zs.append(a[2])
            if side != "north":
                zs.append(b[2])
    check(zs)
    return min(zs), max(zs)


class Resolver:
    def __init__(self, archive):
        self.zip = archive
        self.names = set(archive.namelist())
        self.length = 0
        self.nodes = 0
        # Caches are scoped to this one archive, including texture visibility.
        self.model = lru_cache(maxsize=4096)(self._model)
        self.visible = lru_cache(maxsize=2048)(self._visible)

    def read(self, path):
        info = self.zip.getinfo(path)
        check(info.file_size <= 2**20 and not info.flag_bits & 1)
        self.length += info.file_size
        check(self.length <= 128*2**20)
        return self.zip.read(info)

    def obj(self, path):
        value = json.loads(self.read(path))
        check(isinstance(value, dict))
        return value

    def _visible(self, path):
        key = f"assets/minecraft/textures/{path}.png"
        if key + ".mcmeta" in self.names:
            check("animation" not in self.obj(key + ".mcmeta"))
        return sprite_visible(self.read(key))

    def generated(self, textures):
        low, high = f32(7.51), f32(8.49)
        check("layer0" in textures)
        for layer in range(5):
            key = f"layer{layer}"
            if key not in textures:
                break
            material = textures[key]
            for _ in range(32):
                if not material.startswith("#"):
                    break
                material = textures[material[1:]]
            if self.visible(resource(material)):
                pad = f32(f32(.001)*layer)
                low, high = f32(7.5-pad), f32(8.5+pad)
        return low, high

    def _model(self, key):
        visited, textures = set(), {}
        elements = ground = None
        while key != "builtin/generated":
            check(key not in visited and len(visited) < 32)
            visited.add(key)
            model = self.obj(f"assets/minecraft/models/{key}.json")
            if ground is None:
                ground = model.get("display", {}).get("ground")
            if elements is None and "elements" in model:
                elements = model["elements"]
            for name, texture in model.get("textures", {}).items():
                textures.setdefault(name, texture)
            if "parent" not in model:
                break
            key = resource(model["parent"])
        if elements is not None:
            bounds = cuboid_bounds(elements)
        else:
            check(key == "builtin/generated")
            bounds = self.generated(textures)
        ground = {} if ground is None else ground
        rx, ry, _ = vector(ground.get("rotation", [0, 0, 0]))
        # A Z-axis spin does not change depth. Do not guess for tilted meshes.
        check(rx == 0 and ry == 0)
        scale = vector(ground.get("scale", [1, 1, 1]))[2]
        translate = vector(ground.get("translation", [0, 0, 0]))[2]
        scale = min(4., max(-4., scale))
        offset = f32(min(5., max(-5., translate / 16.)) - scale * .5)
        z = [f32(f32(scale * (endpoint / 16.)) + offset) for endpoint in bounds]
        return min(z), max(z)

    def resolve(self, node, level=0):
        self.nodes += 1
        check(level < 24 and self.nodes <= 512)
        check("transformation" not in node)
        kind = resource(node["type"])
        if kind == "model":
            return self.model(resource(node["model"]))
        def child(n):
            return self.resolve(n, level+1)
        if kind == "composite":
            parts = [child(n) for n in node["models"]]
            check(parts)
            return min(a for a, _ in parts), max(b for _, b in parts)
        prop = resource(node["property"])
        if kind == "select":
            if prop == "display_context":
                matches = []
                for case in node["cases"]:
                    values = case["when"]
                    if "ground" in (values if isinstance(values, list) else [values]):
                        matches.append(case["model"])
                check(len(matches) <= 1)
                return child(matches[0] if matches else node["fallback"])
            choices = [node["fallback"]] + [case["model"] for case in node["cases"]]
        elif kind == "condition":
            if prop in ("using_item", "fishing_rod/cast"):
                return child(node["on_false"])
            choices = [node["on_false"], node["on_true"]]
        elif kind == "range_dispatch":
            if prop == "use_cycle":
                # Dropped items have no living owner. UseCycle returns 0.
                eligible = [(number(c["threshold"]), c["model"]) for c in node["entries"]
                            if number(c["threshold"]) <= 0]
                return child(max(eligible, key=lambda t: t[0])[1] if eligible else node["fallback"])
            choices = [node["fallback"]] + [e["model"] for e in node["entries"]]
        else:
            raise Unknown
        # Unknown stack/component state is safe only if every branch agrees.
        ranges = {child(c) for c in choices}
        check(len(ranges) == 1)
        return ranges.pop()


def derive(jar):
    with zipfile.ZipFile(jar) as z:
        paths = z.namelist()
        if len(paths) != len(set(paths)):
            raise ValueError("duplicate JAR entries")
        reader = Resolver(z)
        if reader.obj("version.json").get("id") != "26.4":
            raise ValueError("expected the Minecraft 26.4 game JAR")
        roots = sorted(p for p in paths if ITEM.fullmatch(p))
        check(0 < len(roots) <= 8192)
        depths = {}
        for path in roots:
            reader.nodes = 0
            try:
                node = reader.obj(path)["model"]
                low, high = reader.resolve(node)
                depth = high-low
                check(math.isfinite(depth) and depth >= 0)
            except (KeyError, AttributeError, TypeError, ValueError, OverflowError,
                    RecursionError, zlib.error, struct.error, NotImplementedError):
                continue
            depths["minecraft:" + ITEM.fullmatch(path)[1]] = depth
        if not depths or reader.length > 128*2**20:
            raise ValueError("no usable item table or read budget exceeded")
        return {"format": FORMAT, "depths": depths}, len(roots)


def export(jar, destination):
    output = Path(destination)
    if output.suffix.lower() != ".json":
        raise ValueError("destination must be a new .json file")
    data, count = derive(jar)
    payload = json.dumps(data, allow_nan=False, sort_keys=True, indent=2) + "\n"
    with output.open("x", encoding="utf-8", newline="\n") as stream:
        stream.write(payload)
    return len(data["depths"]), count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jar", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        done, total = export(args.jar, args.destination)
    except (OSError, ValueError, KeyError, zipfile.BadZipFile) as error:
        parser.error(str(error) or "unsupported or malformed archive")
    print(f"Exported {done}/{total} GROUND model depths. Omitted {total-done} unresolved definitions.")


if __name__ == "__main__":
    main()
