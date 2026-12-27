"""Convert a flat folder of local wearables into a new private staging directory.

Each .dae needs its companion .png and may have a .rules file. The result holds
config/cloth/<stem>.json and resource_pack/textures/fpp/cloth/<stem>.png.
Nothing is downloaded, installed or replaced, and a failed run leaves no output.
"""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import sys
import unicodedata
import uuid
from xml.etree import ElementTree
import zlib

import export_cloth_piece as piece

ROOT = Path(__file__).resolve().parents[1]
CONFIG = "physics_cloth_config.json"
MAX_PIECES = 128
MAX_FILE = 16*1024*1024
RESERVED = {"con", "prn", "aux", "nul"} | {f"{d}{n}" for d in ("com", "lpt") for n in range(10)}
ERRORS = (OSError, ValueError, KeyError, IndexError, AttributeError, TypeError,
          OverflowError, RecursionError, ElementTree.ParseError)


def check(condition, message):
    if not condition:
        raise ValueError(message)


def safe_stem(name):
    """Depends on the name alone, so adding pieces never renames existing ones."""
    if re.fullmatch(r"[a-z0-9_-]{1,80}", name) and name not in RESERVED:
        return name
    plain = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode().lower()
    plain = re.sub(r"[^a-z0-9_-]+", "_", plain).strip("_-")[:69] or "cloth"
    return plain + "-" + hashlib.sha256(name.encode("utf-8")).hexdigest()[:10]


def read(path):
    with Path(path).open("rb") as stream:
        data = stream.read(MAX_FILE + 1)
    check(len(data) <= MAX_FILE, "file exceeds input limit")
    return data


# These checks mirror the client loader, where one bad piece rejects the library.
def is_text(value):
    return isinstance(value, str) and 0 < len(value.encode("utf-8")) <= 256 and "\0" not in value


def is_names(value):
    return isinstance(value, list) and len(value) <= 128 and all(map(is_text, value))


def check_depth(value):
    pending = [(value, 1)]
    while pending:
        item, depth = pending.pop()
        if isinstance(item, (dict, list)):
            check(depth < 64, "JSON is nested too deeply")
            pending += [(v, depth + 1) for v in (item.values() if isinstance(item, dict) else item)]


def check_rules(rules):
    for key in ("parts", "breaks", "hideParts", "ignoreParts", "hideArmor"):
        check(key not in rules or is_names(rules[key]), f"invalid rule: {key}")
    check(is_text(rules.get("category", "Unknown")), "invalid rule: category")
    special = rules.get("specialTexture", "")
    check(special == "" or is_text(special), "invalid rule: specialTexture")
    check(isinstance(rules.get("dynamic", True), bool), "invalid rule: dynamic")


def check_mesh(mesh):
    points = [struct.unpack("<3f", struct.pack("<3f", *node[:3])) for node in mesh["nodes"]]
    check(all(sum(v*v for v in p) < 4096 for p in points), "vertex is out of range")
    edges = [tuple(edge) for edge in mesh["lines"]]
    for face in mesh["faces"]:
        check(all(len(c) == 3 and abs(c[1]) <= 64 and abs(c[2]) <= 64 for c in face), "UV is out of range")
        ring = [corner[0] for corner in face]
        edges += zip(ring, ring[1:] + ring[:1])
        if len(ring) == 4:
            edges += [(ring[0], ring[2]), (ring[1], ring[3])]
    check(all(sum((x-y)**2 for x, y in zip(points[a], points[b])) >= 1e-18 for a, b in edges),
          "mesh has a zero-length edge")


def check_png(data):
    check(data[:8] == b"\x89PNG\r\n\x1a\n", "texture is not a PNG")
    offset, kinds = 8, []
    while offset < len(data) and kinds[-1:] != [b"IEND"]:
        check(offset + 12 <= len(data), "texture is truncated")
        size, = struct.unpack_from(">I", data, offset)
        end = offset + 12 + size
        check(end <= len(data), "texture is truncated")
        check(zlib.crc32(data[offset+4:end-4]) == struct.unpack_from(">I", data, end - 4)[0], "texture is corrupt")
        kinds.append(data[offset+4:offset+8])
        if len(kinds) == 1:
            check(kinds[0] == b"IHDR" and size == 13, "texture has no header")
            width, height = struct.unpack_from(">II", data, offset + 8)
            check(0 < width <= 8192 and 0 < height <= 8192, "texture size is unsupported")
        offset = end
    check(kinds[-1:] == [b"IEND"] and b"IDAT" in kinds, "texture is truncated")


def check_config(data):
    """Validate an assignment config and return the piece names it uses."""
    def number(value):
        value = float(value)
        check(math.isfinite(value), "config number is out of range")
        return value

    def constant(_):
        raise ValueError("config is not strict JSON")

    config = json.loads(data.decode("utf-8-sig"), parse_float=number, parse_constant=constant)
    check(isinstance(config, dict), "config must be an object")
    check_depth(config)
    json.dumps(config, ensure_ascii=False).encode("utf-8")  # Rejects lone surrogates.
    for key in ("smooth", "forceArmor", "capePhysics"):
        check(isinstance(config.get(key, False), bool), f"invalid config: {key}")
    distance = config.get("range", 48)
    check(type(distance) in (int, float) and 0 <= distance <= 128, "invalid config: range")
    used, budget = set(), 0
    if "entityCustomizations" in config:
        version = config.get("version", "")
        check(version == "" or is_text(version) or
              isinstance(version, str) and len(version.encode("utf-8")) <= 256, "invalid config: version")
        entities = config["entityCustomizations"]
        check(isinstance(entities, dict) and len(entities) <= 4096, "invalid config: entityCustomizations")
        for key, parts in entities.items():
            check(is_text(key) and isinstance(parts, dict) and len(parts) <= 128, "invalid config: entity entry")
            for part, names in parts.items():
                check(is_text(part) and is_names(names), "invalid config: cloth list")
                budget += len(names) + 1
                used.update(names)
        check(budget <= 32768, "config has too many assignments")
    return used


def convert(source, cloth, textures):
    model = piece.derive(source)
    check(is_text(model["name"]), "piece name is too long")
    check_rules(model["rules"])
    check_depth(model)
    for part in ("cloth", "player"):
        if part in model:
            check_mesh(model[part])
    payload = json.dumps(model, separators=(",", ":"), allow_nan=False, ensure_ascii=False).encode("utf-8") + b"\n"
    check(len(payload) <= MAX_FILE, "converted piece is too large")
    stem = safe_stem(model["name"])
    texture = source.with_suffix(".png")
    # A special texture replaces the companion, so only then may it be absent.
    if texture.exists() or not model["rules"].get("specialTexture"):
        check(texture.is_file(), "companion PNG is missing")
        image = read(texture)
        check_png(image)
        with (textures / f"{stem}.png").open("xb") as stream:
            stream.write(image)
    with (cloth / f"{stem}.json").open("xb") as stream:
        stream.write(payload)
    return model["name"]


def export(source, destination, config=None):
    """Return the exported names and any assigned names missing from the library."""
    source, output = Path(source).resolve(), Path(destination).absolute()
    check(source.is_dir(), "source must be a folder")
    check(not os.path.lexists(output), "destination must be a new directory")
    output = output.resolve()
    check(output.parent.is_dir(), "destination parent must already exist")
    check(not output.is_relative_to(source), "destination must be outside the source folder")
    check(not output.is_relative_to(ROOT) or output.is_relative_to(ROOT / "build"),
          "destination must be outside the project, or under its ignored build folder")
    models = sorted((p for p in source.iterdir() if p.suffix.lower() == ".dae" and p.is_file()),
                    key=lambda p: p.name)
    check(models, "source has no .dae files")
    check(len(models) <= MAX_PIECES, f"the client accepts at most {MAX_PIECES} pieces, found {len(models)}")
    used, settings = set(), None
    if config is not None:
        settings = read(config)
        try:
            used = check_config(settings)
        except ERRORS as error:
            raise ValueError(f"cloth config: {error}") from error
    owners = {}
    for model in models:
        other = owners.setdefault(safe_stem(model.stem), model.name)
        check(other == model.name, f"{other} and {model.name} need the same output name")

    staging = output.with_name(f".{output.name}.{uuid.uuid4().hex}.tmp")
    staging.mkdir()
    try:
        cloth = staging / "config/cloth"
        textures = staging / "resource_pack/textures/fpp/cloth"
        cloth.mkdir(parents=True)
        textures.mkdir(parents=True)
        names, problems = [], []
        for model in models:
            try:
                names.append(convert(model, cloth, textures))
            except ERRORS as error:
                problems.append(f"{model.name}: {error or 'unsupported input'}")
        check(not problems, "nothing exported\n  " + "\n  ".join(problems))
        if settings is not None:
            with (staging / "config" / CONFIG).open("xb") as stream:
                stream.write(settings)
        check(not os.path.lexists(output), "destination must be a new directory")
        staging.rename(output)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    return names, sorted(used - set(names))


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="flat folder of .dae, .png and .rules files")
    parser.add_argument("destination", type=Path, help="new staging directory")
    parser.add_argument("--config", type=Path, help=f"optional {CONFIG} to validate and copy unchanged")
    args = parser.parse_args(arguments)
    try:
        names, missing = export(args.source, args.destination, args.config)
    except ERRORS as error:
        parser.error(str(error) or "unsupported input")
    print(f"Staged {len(names)} cloth pieces. Keep the result private.")
    if missing:
        print(f"{len(missing)} assigned names are not in this library and will be ignored by the client.",
              file=sys.stderr)


if __name__ == "__main__":
    main()
