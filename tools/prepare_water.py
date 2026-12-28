"""Prepare a private, portable advanced water library for the Windows client."""
import argparse
from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import BadZipFile

import shader_cache as cache


def prepare(packs, output, settings, foam_jar=None, *, ripple_size=512):
    """Build outside the game. Publish the index only after every match validates."""
    packs = Path(packs).resolve(strict=True)
    output = Path(output).absolute()
    if not packs.is_dir() or output.resolve().is_relative_to(packs) or output.exists():
        raise ValueError("Choose a new directory outside shaderpacks")
    if settings.mode != "fft":
        raise ValueError("Automatic water uses FFT")
    if ripple_size not in (256, 512, 1024, 2048):
        raise ValueError("Unsupported ripple grid")
    settings.normalized(foam_jar)
    reports, entries = [], {}
    with TemporaryDirectory(dir=output.parent) as temp:
        staged = Path(temp)/"water-library"
        staged.mkdir()
        for file in sorted(packs.iterdir()):
            if file.suffix.lower() != ".zip" or not file.is_file() or file.is_symlink():
                continue
            try:
                raw = cache._bytes(file, 64*cache.MIB)
                profile = cache._check(raw)
            except (ValueError, OSError, BadZipFile, NotImplementedError, RuntimeError):
                reports.append((file.name, "unreadable"))
                continue
            if not profile["exporter_candidate"]:
                reports.append((file.name, "unchanged"))
                continue
            cfg = settings
            if profile["family"] == "bliss-2.1.2-3lr":
                cfg = replace(settings, ripple_size=ripple_size, wind=True, sky=True, liquid="filtered", debris=True)
            try:
                report = cache.prepare(file, cfg, foam_jar=foam_jar)
            except ValueError:
                # An opt-in signature alone cannot guarantee a compatible pack.
                # Keep the rest of the library usable if its resources collide.
                if profile["family"] != cache.water_api.API or cache._bytes(file, 64*cache.MIB) != raw:
                    raise
                reports.append((file.name, "incompatible water API pack"))
                continue
            source = sha256(raw).hexdigest()
            if report["status"] not in ("hit", "created") or report["source_sha256"] != source:
                raise ValueError("Shader changed or adapter unavailable during preparation")
            data = cache._bytes(Path(report["path"]), 64*cache.MIB)
            digest = sha256(data).hexdigest()
            if digest != report["sha256"]:
                raise ValueError("Cache changed during preparation")
            if source not in entries:
                (staged/(digest+".zip")).write_bytes(data)
                entries[source] = digest
            reports.append((file.name, report["family"]))
        if not entries:
            raise ValueError("No supported unmodified packs found")
        index = dict(version=1, build=cache._release(), profiles=entries, enabled=True)
        (staged/"index.json").write_bytes(cache._json(index))
        staged.rename(output)
    return reports


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packs", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0, 0))
    parser.add_argument("--resolution", type=int, choices=(64, 128, 256), default=256,
                        help="FFT grid side per cascade (default 256 at full ocean detail)")
    parser.add_argument("--heading", type=float, default=122.)
    parser.add_argument("--ripple-size", type=int, choices=(256, 512, 1024, 2048), default=512,
                        help="Bliss 3LR ripple grid side. 2048 matches the Java grid and requires 144 MiB for three layers.")
    parser.add_argument("--foam-jar", type=Path)
    cache.export_bliss.foam_options(parser)
    args = parser.parse_args()
    cfg = cache.Settings(mode="fft", origin=args.origin, resolution=args.resolution, heading=args.heading,
                         foam_amount=args.foam_amount, foam_opacity=args.foam_opacity)
    for name, status in prepare(args.packs, args.output, cfg, args.foam_jar, ripple_size=args.ripple_size):
        print(name, status)
