"""Build an optional private weather RP using only the supplied v190b wind SFX."""
import argparse
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
from uuid import NAMESPACE_URL, uuid5
from zipfile import BadZipFile, ZipFile, ZipInfo


EVENT = "fabsphysicspro.weather.wind"
RESOURCE = "sounds/fabsphysicspro/weather/wind"
DEFINITIONS = "assets/physicsmod/sounds.json"
SOURCE = "assets/physicsmod/sounds/wind.ogg"
EXPECTED = "7f665fdecce23fe007f65b522b88089430ed063e38a7f7ff025f8fbe89e8ed70"
KEY = "urn:fabsphysicspro:local:wind-audio"
VERSION = [1, 0, 0]


def read_wind(source):
    with ZipFile(source) as jar:
        files = {}
        for entry in jar.infolist():
            if entry.filename not in (DEFINITIONS, SOURCE):
                continue
            if entry.filename in files:
                raise ValueError(f"Duplicate {entry.filename}")
            files[entry.filename] = entry
        if files.keys() != {DEFINITIONS, SOURCE}:
            raise ValueError("Missing the supplied sound definitions or wind clip")
        if files[DEFINITIONS].file_size > 16384 or files[SOURCE].file_size != 773256:
            raise ValueError("Unexpected v190b metadata or wind file size")
        events = json.loads(jar.read(files[DEFINITIONS]))
        if not isinstance(events, dict) or events.get("wind") != {"sounds": ["physicsmod:wind"]}:
            raise ValueError("Unexpected wind event mapping")
        data = jar.read(files[SOURCE])
        if sha256(data).hexdigest() != EXPECTED:
            raise ValueError("Wind clip differs from the supplied Fabric and Forge v190b archives")
        return data


def pack_bytes(source):
    wind = read_wind(source)
    manifest = {
        "format_version": 2,
        "header": {
            "name": "fABs’ Physics Pro · Wind (local)",
            "description": "Optional wind sound for private use with fABs’ Physics Pro.",
            "uuid": str(uuid5(NAMESPACE_URL, KEY)),
            "version": VERSION,
            "min_engine_version": [1, 20, 20],
        },
        "modules": [{"type": "resources", "uuid": str(uuid5(NAMESPACE_URL, KEY + ":resources")),
                     "version": VERSION}],
    }
    definitions = {
        "format_version": "1.20.20",
        "sound_definitions": {
            EVENT: {"category": "weather", "sounds": [
                {"name": RESOURCE, "is3D": False, "stream": False, "volume": 1.0, "pitch": 1.0}
            ]},
        },
    }
    out = BytesIO()
    with ZipFile(out, "w") as rp:
        for path, content in (("manifest.json", manifest), ("sounds/sound_definitions.json", definitions)):
            rp.writestr(ZipInfo(path), (json.dumps(content, ensure_ascii=False, indent=2) + "\n").encode())
        rp.writestr(ZipInfo(RESOURCE + ".ogg"), wind)
    return out.getvalue()


def export_pcm(source, destination):
    """Export the single, verified clip for continuous local pitch changes."""
    import soundfile as sf

    raw = read_wind(source)
    with sf.SoundFile(BytesIO(raw)) as clip:
        if (clip.samplerate, clip.channels, len(clip)) != (44100, 1, 2776095):
            raise ValueError("Unexpected wind sample format")
        samples = clip.read(dtype="int16")
    data = b"FPPWIND1" + samples.astype("<i2", copy=False).tobytes()
    target = Path(destination)
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("xb") as output:
        output.write(data)
    return sha256(data).hexdigest()


def export(source, destination):
    target = Path(destination)
    if target.suffix.lower() != ".mcpack":
        raise ValueError("Use a new .mcpack destination")
    data = pack_bytes(source)
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("xb") as output:
        output.write(data)
    return sha256(data).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="User-supplied 26.4 v190b Fabric or Forge JAR")
    parser.add_argument("destination", type=Path, help="New private .mcpack or wind.pcm path")
    args = parser.parse_args()
    try:
        if args.destination.name == "wind.pcm":
            digest = export_pcm(args.source, args.destination)
        else:
            digest = export(args.source, args.destination)
    except (BadZipFile, ValueError, RuntimeError, OSError, ImportError) as error:
        parser.error(str(error))
    print(f"Local pack {args.destination}\nEvent {EVENT}\nSHA-256 {digest}")
