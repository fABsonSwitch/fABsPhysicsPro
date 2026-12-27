"""Create a private frame-zero particle sprite table from the local 26.4 Java game JAR.

Contains game-derived colors. Keep this optional file local and out of distributions.
"""
import argparse
import json
import struct
import zipfile
import zlib
from pathlib import Path

if __package__:
    from .export_item_depths import ITEM, Resolver, check, resource
else:
    from export_item_depths import ITEM, Resolver, check, resource

FORMAT = "fABsPhysicsPro/item-masks-v1"


def frame_size(width, height, metadata):
    if "animation" in metadata:
        animation = metadata["animation"]
        check(isinstance(animation, dict))
        if "width" in animation or "height" in animation:
            w, h = animation.get("width", width), animation.get("height", height)
        else:
            w = h = min(width, height)
    else:
        w, h = width, height
    check(type(w) is int and type(h) is int and 0 < w <= 32 and 0 < h <= 32)
    check(width % w == height % h == 0)
    return w, h


def chunks(data):
    check(data.startswith(b"\x89PNG\r\n\x1a\n"))
    pos = 8
    while pos + 12 <= len(data):
        size, tag = struct.unpack_from(">I4s", data, pos)
        end = pos + 8 + size
        check(end + 4 <= len(data))
        check(zlib.crc32(data[pos+4:end]) == struct.unpack_from(">I", data, end)[0])
        yield tag, data[pos+8:end]
        pos = end + 4
        if tag == b"IEND":
            check(size == 0 and pos == len(data))
            return
    check(False)


def unfilter(row, previous, mode, step):
    check(mode <= 4)
    if mode == 0:
        return
    for i in range(len(row)):
        a = row[i-step] if i >= step else 0
        b = previous[i]
        c = previous[i-step] if i >= step else 0
        if mode == 4:
            predicted = a + b - c
            delta = [abs(v-predicted) for v in (a, b, c)]
            add = (a, b, c)[delta.index(min(delta))]
        else:
            add = (0, a, b, (a+b)//2)[mode]
        row[i] = (row[i] + add) & 255


def frame_zero(data, metadata):
    # A small bounded decoder for vanilla non-interlaced PNGs. Row filters
    # use bytes per pixel rounded up, including packed indexed images.
    source = chunks(data)
    name, header = next(source)
    check(name == b"IHDR" and len(header) == 13)
    width, height, bits, kind, method, filters, interlaced = struct.unpack(">IIBBBBB", header)
    check(0 < width * height <= 512*512 and not (method or filters or interlaced))
    w, h = frame_size(width, height, metadata)
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[kind]
    check(bits == 8 or (kind == 3 and bits in (1, 2, 4)))
    palette, transparency, compressed = [], b"", bytearray()
    for tag, chunk in source:
        if tag == b"PLTE":
            check(not palette and 0 < len(chunk) <= 768 and len(chunk) % 3 == 0)
            palette = [int.from_bytes(chunk[i:i+3], "big") for i in range(0, len(chunk), 3)]
        elif tag == b"tRNS":
            check(not transparency and chunk)
            transparency = chunk
        elif tag == b"IDAT":
            compressed.extend(chunk)
        else:
            check(tag == b"IEND" or tag[0] & 32)
    if kind == 3:
        check(0 < len(palette) <= 1 << bits and len(transparency) <= len(palette))
    elif transparency:
        check(kind in (0, 2) and len(transparency) == 2*channels)
        transparency = bytes(struct.unpack(">"+"H"*channels, transparency))
    stride = (width * channels * bits + 7) // 8
    size = (stride + 1) * height
    inflater = zlib.decompressobj()
    raw = inflater.decompress(compressed, size + 1)
    check(len(raw) == size and inflater.eof and not inflater.unused_data)
    previous = bytes(stride)
    alpha, rgb = [], []
    for y in range(h):
        start = y*(stride+1)
        row = bytearray(raw[start+1:start+1+stride])
        unfilter(row, previous, raw[start], channels)
        for x in range(w):
            if kind == 3:
                index = (row[x*bits//8] >> (8-bits-x*bits % 8)) & ((1 << bits)-1)
                check(index < len(palette))
                rgb.append(palette[index])
                alpha.append(transparency[index] if index < len(transparency) else 255)
            else:
                pixel = row[x*channels:(x+1)*channels]
                rgb.append(pixel[0]*0x010101 if kind in (0, 4) else int.from_bytes(pixel[:3], "big"))
                alpha.append(pixel[-1] if kind in (4, 6) else (0 if pixel == transparency else 255))
        previous = row
    check(any(alpha))
    return {"width": w, "height": h, "alpha": alpha, "rgb": rgb}


class Materials(Resolver):
    def _model(self, key):
        visited, textures = set(), {}
        while key != "builtin/generated":
            check(key not in visited and len(visited) < 32)
            visited.add(key)
            model = self.obj(f"assets/minecraft/models/{key}.json")
            for name, texture in model.get("textures", {}).items():
                textures.setdefault(name, texture)
            if "parent" not in model:
                break
            key = resource(model["parent"])
        if key == "builtin/generated":
            textures.setdefault("particle", "#layer0")
        slot = "particle"
        for _ in range(32):
            value = textures[slot]
            if not value.startswith("#"):
                # Resolver reduces a composite to its minimum and maximum.
                # Equal endpoints mean every possible material agrees.
                texture = resource(value)
                return texture, texture
            slot = value[1:]
        check(False)

    def sprite(self, texture):
        name = f"assets/minecraft/textures/{texture}.png"
        meta = name + ".mcmeta"
        return frame_zero(self.read(name), self.obj(meta) if meta in self.names else {})


def derive(jar):
    masks, cache = {}, {}
    with zipfile.ZipFile(jar) as z:
        reader = Materials(z)
        if len(reader.names) != len(z.infolist()):
            raise ValueError("duplicate JAR entries")
        if reader.obj("version.json").get("id") != "26.4":
            raise ValueError("expected the Minecraft 26.4 game JAR")
        roots = sorted(p for p in reader.names if ITEM.fullmatch(p))
        check(0 < len(roots) <= 8192)
        for path in roots:
            reader.nodes = 0
            try:
                texture, other = reader.resolve(reader.obj(path)["model"])
                check(texture == other)
                if texture not in cache:
                    cache[texture] = reader.sprite(texture)
            except (KeyError, AttributeError, TypeError, ValueError, OverflowError,
                    RecursionError, zlib.error, struct.error, NotImplementedError):
                continue
            masks["minecraft:" + ITEM.fullmatch(path)[1]] = cache[texture]
        if not masks or reader.length > 128*2**20:
            raise ValueError("no usable item masks or read budget exceeded")
    return {"format": FORMAT, "masks": masks}, len(roots)


def export(jar, destination):
    out = Path(destination)
    if out.suffix.lower() != ".json":
        raise ValueError("destination must be a new .json file")
    data, count = derive(jar)
    with out.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(data, stream, separators=(",", ":"), sort_keys=True)
        stream.write("\n")
    return len(data["masks"]), count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jar", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        done, total = export(args.jar, args.destination)
    except (OSError, ValueError, KeyError, zipfile.BadZipFile) as error:
        parser.error(str(error) or "unsupported or malformed archive")
    print(f"Exported {done}/{total} item masks. Keep this game-derived file private.")


if __name__ == "__main__":
    main()
