"""Create a private, optional Bedrock splash RP from a local Physics Mod Pro v190b JAR."""
import argparse
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
from uuid import NAMESPACE_URL, uuid5
from zipfile import BadZipFile, ZipFile, ZipInfo


EVENT = "fabsphysicspro.water.splash"
JAVA_EVENT = "splash_sound"
ASSETS = "assets/physicsmod/"
STEMS = tuple(f"splash_{i}" for i in range(3))
# The two supplied loaders have identical assets. Accept only these three SFX.
EXPECTED = (
    (30080, "fc35a4f41d62b6074c196effd759e068e80678fa8e0c04825e81b8d9b3779023"),
    (32502, "cb7604455eb098f5d26ec87309ac82744eb07691a867a757ff7fc8611e451653"),
    (31074, "88486b91853a314062430a68d502b489a6da7baadf3970f59cfe691f4c38c9f0"),
)
PATHS = tuple(f"sounds/fabsphysicspro/water/{name}" for name in STEMS)
PACK_KEY = "urn:fabsphysicspro:local:water-audio"
VERSION = [1, 0, 0]


def read_splashes(source):
    with ZipFile(source) as jar:
        allowed = {ASSETS + "sounds.json", *(ASSETS + f"sounds/{s}.ogg" for s in STEMS)}
        entries = {}
        for info in jar.infolist():
            if info.filename in allowed:
                if info.filename in entries:
                    raise ValueError(f"Duplicate JAR entry {info.filename}")
                entries[info.filename] = info
        if entries.keys() != allowed:
            raise ValueError("Missing the v190b sound declaration or one of its splash variants")
        definition = entries[ASSETS + "sounds.json"]
        if definition.file_size > 16384:
            raise ValueError("Unexpected sounds.json size")
        events = json.loads(jar.read(definition))
        expected_event = {"sounds": [f"physicsmod:{stem}" for stem in STEMS]}
        if not isinstance(events, dict) or events.get(JAVA_EVENT) != expected_event:
            raise ValueError("The splash event does not match the supplied v190b loaders")
        sounds = []
        for name, (length, digest) in zip(STEMS, EXPECTED):
            info = entries[ASSETS + f"sounds/{name}.ogg"]
            if info.file_size != length:
                raise ValueError(f"Unexpected file size for {name}")
            data = jar.read(info)
            if sha256(data).hexdigest() != digest:
                raise ValueError(f"Unexpected v190b audio for {name}")
            sounds.append(data)
        return sounds


def pack_bytes(source):
    sounds = read_splashes(source)
    manifest = {
        "format_version": 2,
        "header": {
            "name": "fABs’ Physics Pro · Water sounds (local)",
            "description": "Optional client splash variants for fABs’ Physics Pro. For local use only.",
            "uuid": str(uuid5(NAMESPACE_URL, PACK_KEY)),
            "version": VERSION,
            "min_engine_version": [1, 20, 20],
        },
        "modules": [{
            "type": "resources",
            "uuid": str(uuid5(NAMESPACE_URL, PACK_KEY + ":resources")),
            "version": VERSION,
        }],
    }
    definitions = {
        "format_version": "1.20.20",
        "sound_definitions": {
            EVENT: {
                "category": "ambient",
                "min_distance": 0.0,
                "max_distance": 16.0,
                "sounds": list(PATHS),
            }
        },
    }
    result = BytesIO()
    with ZipFile(result, "w") as rp:
        for path, document in (("manifest.json", manifest), ("sounds/sound_definitions.json", definitions)):
            rp.writestr(ZipInfo(path), (json.dumps(document, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))
        for path, data in zip(PATHS, sounds):
            rp.writestr(ZipInfo(path + ".ogg"), data)
    return result.getvalue()


def export(source, destination):
    target = Path(destination)
    if target.suffix.lower() != ".mcpack":
        raise ValueError("Use an unused .mcpack output path")
    payload = pack_bytes(source)
    target.parent.mkdir(exist_ok=True, parents=True)
    with target.open("xb") as stream:
        stream.write(payload)
    return sha256(payload).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Fabric or Forge Physics Mod Pro v190b 26.4 JAR")
    parser.add_argument("destination", type=Path, help="New local .mcpack file")
    args = parser.parse_args()
    try:
        digest = export(args.source, args.destination)
    except (BadZipFile, ValueError, RuntimeError, OSError) as exc:
        parser.error(str(exc))
    print(f"Local resource pack written to {args.destination}")
    print(f"Event {EVENT} with {len(PATHS)} variants")
    print(f"SHA-256 {digest}")


if __name__ == "__main__":
    main()
