"""Export v190b client settings into a new staging directory without editing either game."""
import argparse
import json
import math
from pathlib import Path
from zipfile import ZipFile


# ConfigClient reads different JSON keys for these three public fields.
ALIASES = {"oceanParticles": "oceanParticles2", "oceanRipples": "oceanPuddles",
           "snowQuality": "snowChunkSize"}
GROUPS = {
    "config": {"oceanPhysics": bool, "oceanParticles": bool},
    "debris": {"sprintingPhysicsParticles": bool, "blockPhysicsRange": (float, 0, 1e12)},
    "weather": {"weatherParticles": bool, "windPhysics": bool,
                **{"weather"+kind+"Strength": (float, 0, 100) for kind in ("Clear","Rain","Thunder")},
                **{"weather"+kind+"ParticleAmount": (int, 0, 1000) for kind in ("Rain","Thunder")}},
    "snow": {"snowPhysics": bool, "snowTracks": bool, "snowTrackDistance": (float, 4, 240),
             "snowTrackEntities": (int, 1, 60), "snowQuality": (int, 0, 1)},
    "surface": {"oceanRipples": bool, "oceanRainPuddleAmount": (float, 0, 1),
                "oceanRainDropParticles": bool,
                **{"particle"+kind+"Opacity": (float, 0, 1) for kind in ("Rain","Snow","Dust")}},
}
LOCAL = {"weather": {"extraParticlesPerTick": 12}, "surface": {"nativePrecipitation": True}}


def translate(values):
    result, used = {}, set()
    for group, fields in GROUPS.items():
        mapped = {"version": 1, **LOCAL.get(group, {})}
        for dest, rule in fields.items():
            key = ALIASES.get(dest, dest)
            value = values.get(key)
            if rule is bool:
                valid = type(value) is bool
            else:
                kind, lo, hi = rule
                valid = (type(value) in (int, float) and lo <= value <= hi and
                         math.isfinite(value) and (kind is float or type(value) is int))
            if not valid:
                raise ValueError(f"Missing or invalid setting {key!r} for {group}.json")
            mapped[dest] = value
            used.add(key)
        result[group] = mapped
    report = {"mapped": sorted(used), "native_defaults": LOCAL,
              "unmapped": sorted(set(values)-used)}
    return result, report


def export(profile, output):
    jar = profile/"mods"/"physics-mod-pro-v190b-fabric-mc-26.4.jar"
    with ZipFile(jar) as z:
        mod = json.loads(z.read("fabric.mod.json"))
        if mod["id"] != "physicsmod" or mod["version"] != "3.2.8":
            raise ValueError("Expected Physics Mod 3.2.8 for Fabric 26.4")
    path = profile/"config"/"physicsmod"/"physics_client_config.json"
    result, report = translate(json.loads(path.read_text(encoding="utf-8-sig")))
    # Keep the report separate from files that the client reads.
    output.mkdir(parents=True, exist_ok=False)
    (output/"config").mkdir()
    for group, data in result.items():
        (output/"config"/(group+".json")).write_text(json.dumps(data, indent=2)+"\n", encoding="utf-8")
    (output/"coverage.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf-8")
    print(f"{len(report['mapped'])} settings in {len(result)} files, {len(report['unmapped'])} unmapped")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("profile", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    export(args.profile, args.output)
