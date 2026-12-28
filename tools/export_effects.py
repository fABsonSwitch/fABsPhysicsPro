"""Package Bedrock effects, optionally including the four local v190b splash sprites."""
import argparse
import hashlib
import json
from pathlib import Path
from zipfile import ZipFile, ZipInfo

PACK = Path(__file__).resolve().parents[1] / "packs/PhysicsPro"
HASHES = (
    "b19a393b99fae3c2456893f435b3776b5fe0f2d08a2d6e366e4c6ac4fe8312f0",
    "cd9919254aa789c18085450be7da0b8dd005120e696740816493ed9d28aab9a8",
    "d57c3cc0fb34abb0d232cf170b4985a3228b5a6d9ffbdd387aa79bce7676a639",
    "f8002843e54992024d208305fba50f364fbe94bbac29e3e53b79112b382d7c7c",
)


def effects(jar=None):
    files = {}
    identifiers = set()
    for name in ["manifest.json", "particles/ocean_splash.json", "particles/rain_streak.json",
                 "particles/snow_flake.json", "particles/desert_dust.json"]:
        content = json.loads((PACK / name).read_text(encoding="utf-8"))
        if name != "manifest.json":
            description = content["particle_effect"]["description"]
            identifier = description["identifier"]
            if identifier in identifiers or not identifier.startswith("fabsphysicspro:"):
                raise ValueError("Invalid effect ID")
            identifiers.add(identifier)
        files[name] = json.dumps(content, separators=(",", ":")).encode()
    if jar:
        with ZipFile(jar) as source:
            for i, digest in enumerate(HASHES):
                stem = f"splash_{i}"
                name = f"assets/physicsmod/textures/particle/{stem}.png"
                if source.namelist().count(name) != 1 or source.getinfo(name).file_size > 1048576:
                    raise ValueError(f"Missing or invalid sprite {stem}")
                png = source.read(name)
                if hashlib.sha256(png).hexdigest() != digest:
                    raise ValueError(f"Unexpected sprite {stem}")
                texture = f"textures/fabsphysicspro/{stem}"
                files[texture + ".png"] = png
                effect = json.loads(files["particles/ocean_splash.json"])
                desc = effect["particle_effect"]["description"]
                desc["identifier"] += f"_{i}"
                desc["basic_render_parameters"]["texture"] = texture
                files[f"particles/ocean_{stem}.json"] = json.dumps(effect, separators=(",", ":")).encode()
    return files


def export(destination, jar=None, signals=False):
    from splash_contact import contact_files
    from weather_atlas import ASSET as weather_atlas
    files = effects(jar)
    files["pack_icon.png"] = (PACK.parents[1] / "icon.png").read_bytes()
    files.update(contact_files(files))
    from blast_effects import blast_files
    files.update(blast_files(files))
    from liquid_effect import liquid_files, rgba_png
    files.update(liquid_files())
    # Particle colour and shader data must not depend on a menu texture.
    files["textures/particle/fpp_solid.png"] = rgba_png(1, 1, b"\x00\xff\xff\xff\xff")
    files[weather_atlas] = (PACK/weather_atlas).read_bytes()
    files["textures/fpp/smoke.png"] = (PACK / "textures/fpp/smoke.png").read_bytes()
    files["textures/fpp/fire.png"] = (PACK / "textures/fpp/fire.png").read_bytes()
    files["textures/fpp/volumetric.png"] = (PACK / "textures/fpp/volumetric.png").read_bytes()
    for name in ("textures/terrain_texture.json", "textures/fpp/mining_clear.png"):
        files[name] = (PACK / name).read_bytes()
    if signals:
        files["particles/liquid_surface.json"] = (PACK / "particles/liquid_surface.json").read_bytes()
        files["particles/ripple_signal.json"] = (PACK.parents[1] / "shaders/ripple_signal.json").read_bytes()
    with ZipFile(destination, "x") as target:
        for name, data in files.items():
            target.writestr(ZipInfo(name), data)
    with ZipFile(destination) as result:
        if set(result.namelist()) != set(files) or any(result.read(k) != v for k, v in files.items()):
            raise ValueError("Pack verification failed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--local-jar", type=Path, help="Private use only. Keep this output out of published builds.")
    parser.add_argument("--signals", action="store_true", help="Include the experimental local Bliss ripple and liquid channels")
    args = parser.parse_args()
    export(args.destination, args.local_jar, args.signals)
