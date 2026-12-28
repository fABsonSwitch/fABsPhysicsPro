"""Build or reuse a private offline shader ZIP. Never installs or activates it."""
import argparse
from dataclasses import asdict, dataclass, replace
from hashlib import sha256
from io import BytesIO
import json
import math
import os
from pathlib import Path
import re
import stat
import struct
from tempfile import TemporaryDirectory
from zipfile import BadZipFile, ZipFile

import export_bliss
import export_complementary
import export_debris
import export_fft
import export_layered
import export_liquid
import advanced_water
import export_makeup
import export_spooklementary
import export_photon
import export_particle_fog
import export_ripples
import export_sky
import shader_profile
import water_api

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "build" / "shader-cache"
VERSION = 1
MIB = 1 << 20


@dataclass(frozen=True)
class Settings:
    mode: str = "classic"
    origin: tuple = (0, 0)
    detail: float = 1.
    resolution: int | None = None
    heading: float = 122.
    ripple_size: int = 0
    wind: bool = False
    liquid: str = "off"
    radius: float = .075
    debris: bool = False
    sky: bool = False
    foam_amount: float = .8
    foam_opacity: float = .5

    def __post_init__(self):
        if self.resolution is None:
            # Keep Classic cache keys stable. Advanced detail 1 uses a 256² grid.
            object.__setattr__(self, "resolution", 256 if self.mode == "fft" else 128)

    def normalized(self, foam_jar):
        if self.mode not in ("classic", "fft") or self.liquid not in ("off", "raw", "filtered"):
            raise ValueError("Unknown ocean or liquid mode")
        if (not isinstance(self.origin, (tuple, list)) or len(self.origin) != 2 or
                any(type(n) is not int or abs(n) > 30_000_000 for n in self.origin)):
            raise ValueError("Expected two integer origin coordinates inside the world")
        if (type(self.ripple_size) is not int or self.ripple_size not in (0, 256, 512, 1024, 2048) or
                type(self.resolution) is not int or self.resolution not in (64, 128, 256) or
                any(type(v) is not bool for v in (self.wind, self.debris, self.sky))):
            raise ValueError("Invalid simulation settings")
        values = self.detail, self.heading, self.radius, self.foam_amount, self.foam_opacity
        if any(type(v) not in (int, float) or not math.isfinite(v) for v in values):
            raise ValueError("Expected finite numeric settings")
        if not 0 <= self.detail <= 1 or not .025 <= self.radius <= .25:
            raise ValueError("Invalid Classic detail or liquid radius")
        if self.liquid != "filtered" and self.radius != .075:
            raise ValueError("Radius requires filtered liquid")
        if self.mode == "classic" and (self.resolution != 128 or self.heading != 122. or self.wind):
            raise ValueError("Heading, resolution and wind require FFT")
        if self.mode == "fft" and self.detail != 1.:
            raise ValueError("Detail only applies to Classic")
        if self.wind and not self.ripple_size:
            raise ValueError("Wind requires a ripple receiver")
        amount, opacity = export_bliss.foam_controls(self.foam_amount, self.foam_opacity, foam_jar)
        return replace(self, origin=tuple(self.origin), heading=export_fft.normalized(self.heading),
                       radius=float(self.radius), detail=float(self.detail), foam_amount=amount, foam_opacity=opacity)


def _json(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), allow_nan=False).encode()


def _tools():
    # Include every shader helper, even if unused by a particular combination.
    modules = [water_api, export_fft.foam_mips, advanced_water, export_makeup, export_spooklementary, export_bliss, export_complementary, export_debris, export_fft, export_layered, export_liquid,
               export_ripples, export_sky, export_photon, export_particle_fog, shader_profile]
    paths = [Path(__file__), *(Path(m.__file__) for m in modules)]
    # The foam level atlas is decoded through these helpers.
    paths += [Path(__file__).with_name(n) for n in ("export_item_depths.py", "export_item_masks.py")]
    paths += [p for p in (ROOT/"shaders").iterdir() if p.suffix in shader_profile.TEXT]
    tree = {p.resolve().relative_to(ROOT).as_posix(): sha256(p.read_bytes()).hexdigest() for p in paths}
    return sha256(_json(tree)).hexdigest()


def _release():
    version = re.search(r'^local version = "([^"]+)"', (ROOT/"common.lua").read_text(encoding="utf-8"), re.M)
    if not version:
        raise ValueError("Missing project version")
    return version[1]


def _bytes(path, limit):
    if not path.is_file() or path.stat().st_size > limit:
        raise ValueError("Expected a bounded regular file")
    with path.open("rb") as stream:
        data = stream.read(limit+1)
    if len(data) > limit:
        raise ValueError("Oversized input")
    return data


def _check(raw):
    with ZipFile(BytesIO(raw)) as z:
        entries = z.infolist()
        if (len(entries) > 4096 or sum(i.file_size for i in entries) > 128*MIB or
                any(i.file_size > 32*MIB or stat.S_ISLNK(i.external_attr >> 16) for i in entries)):
            raise ValueError("Unsafe or oversized shader archive")
        if z.testzip() is not None:
            raise BadZipFile("Shader archive failed CRC validation")
    return shader_profile.inspect_pack(BytesIO(raw))


def _particle_fog(path, work):
    # Only apply the near-particle pass to the exact compatible 3LR stages.
    with ZipFile(path) as z:
        for name, expected in export_particle_fog.DIGESTS.items():
            if name not in z.namelist() or z.getinfo(name).file_size > 65536:
                return path
            if sha256(z.read(name).replace(b"\r\n", b"\n")).hexdigest() != expected:
                return path
    destination = work / "particle-fog.zip"
    export_particle_fog.export(path, destination)
    return destination


def _build(source, work, cfg, jar):
    path = work/"base.zip"
    options = dict(origin=cfg.origin, foam_jar=jar, foam_amount=cfg.foam_amount, foam_opacity=cfg.foam_opacity)
    if cfg.mode == "fft":
        export_fft.export(source, path, resolution=cfg.resolution, heading=cfg.heading,
                          ripple_size=cfg.ripple_size or None, wind=cfg.wind, **options)
    elif cfg.ripple_size:
        export_ripples.export(source, path, detail=cfg.detail, simulation=True, size=cfg.ripple_size, **options)
    else:
        export_bliss.export(source, path, depth=True, hull=True, detail=cfg.detail, **options)
    for enabled, stage, extra in (
            (cfg.ripple_size, export_layered, {}),
            (cfg.liquid != "off", export_liquid, {"filtered":cfg.liquid == "filtered", "radius":cfg.radius}),
            (cfg.debris, export_debris, {}),
            (cfg.sky, export_sky, {})):
        if enabled:
            next_path = work/(stage.__name__+".zip")
            stage.export(path, next_path, **extra)
            path = next_path
    return _particle_fog(path, work) if cfg.sky and cfg.debris else path


def _adapter(exporter):
    def build(source, work, cfg, jar):
        path = work/(cfg.mode+".zip")
        if cfg.mode == "fft":
            exporter.export_advanced(source, path, origin=cfg.origin, heading=cfg.heading,
                                     resolution=cfg.resolution, foam_jar=jar,
                                     foam_amount=cfg.foam_amount, foam_opacity=cfg.foam_opacity)
        else:
            exporter.export(source, path, origin=cfg.origin, detail=cfg.detail)
        return path
    return build


def _verify(raw, cfg, family):
    name = next((k for k,v in shader_profile.CLASSIC.items() if family in v.values()), "bliss")
    if family == water_api.API:
        name = family
    comp = name == "complementary"
    info = _check(raw)
    if (info["family"] != name+"-adapted-layout" or info["issues"] or info["java_api_calls"] != comp or
            info["export_tag"] != cfg.mode):
        raise ValueError("Unexpected adapter profile")
    prefix = ((b"FPP-tris-v2" if cfg.debris else b"") + (b"FPP-liquid" if cfg.liquid != "off" else b"") +
              (b"FPP-layeredFPP-ripples" if cfg.ripple_size else b"") + (b"FPP-windFPP-syncFPP-holdFPP-tune1" if cfg.wind else b""))
    if name != "bliss":
        prefix = ("FPP-"+name).encode("ascii")
    if cfg.mode == "fft":
        tag = struct.pack("<iifI", *cfg.origin, cfg.heading, cfg.resolution) + export_fft.SIGNATURE
    else:
        tag = struct.pack("<ii", *cfg.origin) + b"fABsPhysicsPro/Bliss-depth-v2"
    with ZipFile(BytesIO(raw)) as z:
        if z.comment != prefix+tag:
            raise ValueError("Unexpected adapter ZIP metadata")


def _plain(path):
    if path.is_symlink() or getattr(path,"is_junction",lambda: False)():
        raise ValueError("Cache links are not allowed")


def _cache_dir(directory):
    directory = Path(directory).absolute()
    if ".." in directory.parts or not directory.is_relative_to(CACHE):
        raise ValueError("Cache must be inside build/shader-cache")
    here = ROOT
    for part in directory.relative_to(ROOT).parts:
        here = here/part
        _plain(here)
        here.mkdir(exist_ok=True)
    return directory


def _hit(folder, identity, cfg):
    target, receipt = folder/"adapted.zip", folder/"manifest.json"
    for path in (folder, target, receipt):
        _plain(path)
    if not folder.is_dir() or not target.is_file() or not receipt.is_file():
        return None
    try:
        manifest = json.loads(_bytes(receipt, 8192))
        raw = _bytes(target, 64*MIB)
        digest = sha256(raw).hexdigest()
        if manifest != {"identity": identity, "sha256": digest}:
            return None
        _verify(raw, cfg, identity["family"])
        return digest
    except (BadZipFile, ValueError, NotImplementedError):
        return None


def prepare(source, settings=Settings(), *, foam_jar=None, cache_dir=CACHE):
    """Return a report. A fallback leaves the input alone and creates no cache."""
    source = Path(source).resolve(strict=True)
    raw = _bytes(source, 64*MIB)
    profile = _check(raw)
    report = {"family": profile["family"], "effect_support": "unverified", "source": str(source),
              "source_sha256": sha256(raw).hexdigest(), "status": "fallback", "path": str(source)}
    if profile["family"] == water_api.API and settings.mode != "fft":
        return dict(report, reason="Water API v1 requires Advanced water")
    build = {"water_api.py": _adapter(water_api),
             "export_photon.py": _adapter(export_photon),
             "export_makeup.py": _adapter(export_makeup),
             "export_spooklementary.py": _adapter(export_spooklementary),
             "export_complementary.py": _adapter(export_complementary),
             "export_bliss.py": _build}.get(profile["exporter_candidate"])
    if build is None:
        return dict(report, reason="No matching unmodified exporter profile")
    if build is not _build and settings.mode == "classic" and foam_jar is not None:
        return dict(report, reason="Select FFT to use the foam texture with this shader")
    cfg = settings.normalized(foam_jar)
    if profile["family"] != "bliss-2.1.2-3lr" and (
            cfg.sky or cfg.debris or cfg.liquid != "off" or cfg.ripple_size):
        return dict(report, reason="Ripple relay, sky, liquid and debris stages require the matched Bliss 3LR layout")
    foam = _bytes(Path(foam_jar), 192*MIB) if foam_jar is not None else None
    identity = {"schema": VERSION, "version": _release(), "tools": _tools(), "family": profile["family"],
                "source": report["source_sha256"], "settings": json.loads(_json(asdict(cfg))),
                "foam": sha256(foam).hexdigest() if foam is not None else None}
    key = sha256(_json(identity)).hexdigest()
    cache = _cache_dir(cache_dir)
    for n in range(16):
        folder = cache/(key if not n else f"{key}-{n}")
        target = folder/"adapted.zip"
        if os.path.lexists(folder):
            digest = _hit(folder, identity, cfg)
            if digest:
                return dict(report, status="hit", key=key, path=str(target), sha256=digest)
            continue
        with TemporaryDirectory(dir=cache) as tmp:
            work = Path(tmp)
            src = work/"source.zip"
            src.write_bytes(raw)
            adapted = build(src, work, cfg, BytesIO(foam) if foam is not None else None)
            _plain(adapted)
            if adapted.parent != work or adapted == src:
                raise ValueError("Invalid staged output location")
            result = _bytes(adapted, 64*MIB)
            _verify(result, cfg, identity["family"])
            digest = sha256(result).hexdigest()
            if (_tools() != identity["tools"] or _release() != identity["version"] or
                    _bytes(source, 64*MIB) != raw or
                    (foam is not None and _bytes(Path(foam_jar), 192*MIB) != foam)):
                raise ValueError("Adapter files or source changed during preparation")
            ready = work/"ready"
            ready.mkdir()
            adapted.rename(ready/"adapted.zip")
            (ready/"manifest.json").write_bytes(_json({"identity": identity, "sha256": digest}))
            try:
                ready.rename(folder)
            except OSError:
                if not os.path.lexists(folder):
                    raise
                hit = _hit(folder, identity, cfg)
                if hit:
                    return dict(report, status="hit", key=key, path=str(target), sha256=hit)
                continue
        return dict(report, status="created", key=key, path=str(target), sha256=digest)
    raise ValueError("Too many invalid cache entries for this key")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source")
    parser.add_argument("--mode", choices=("classic","fft"), default="classic")
    parser.add_argument("--origin", type=int, nargs=2, default=(0,0))
    parser.add_argument("--detail", type=float, default=1.)
    parser.add_argument("--resolution", type=int, choices=(64,128,256))
    parser.add_argument("--heading", type=float, default=122.)
    parser.add_argument("--ripple-size", type=int, choices=(256,512,1024,2048), default=0)
    parser.add_argument("--wind", action="store_true")
    parser.add_argument("--liquid", choices=("off","raw","filtered"), default="off")
    parser.add_argument("--radius", type=float, default=.075)
    parser.add_argument("--debris", action="store_true")
    parser.add_argument("--sky", action="store_true")
    parser.add_argument("--foam-jar", type=Path)
    export_bliss.foam_options(parser)
    args = vars(parser.parse_args())
    src, jar = args.pop("source"), args.pop("foam_jar")
    try:
        print(json.dumps(prepare(src, Settings(**args), foam_jar=jar), indent=2))
    except (OSError, BadZipFile, ValueError, KeyError, NotImplementedError) as error:
        parser.error(str(error))
