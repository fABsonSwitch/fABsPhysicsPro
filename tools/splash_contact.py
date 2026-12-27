"""Generate optional collision-aware alternatives to the local ocean splash effects."""
import argparse
import copy
import json
from pathlib import Path
import re

BASE = re.compile(r"fabsphysicspro:ocean_splash(?:_[0-3])?")
LIFE = 19


def _horizontal(axis):
    # A clipped horizontal component always ends at its first contact.
    stop = f"v.fpp_ct{axis}"
    speed = f"v.fpp_v{axis}"
    return (
        f"t.n=math.clamp(20*v.particle_age,0,{stop});"
        "t.k=math.floor(t.n);t.f=math.pow(0.96,t.k);"
        f"t.d={speed}*((1-t.f)*25+(t.n-t.k)*t.f);"
        f"t.e={speed}*(1-math.pow(0.96,{stop}))*25;"
        f"return t.d+(v.fpp_c{axis}-t.e)*math.clamp(t.n-{stop}+1,0,1);"
    )


def _vertical(start, end):
    # MoLang has no particle-local variable array. A balanced selection uses
    # at most five decisions per frame and preserves fractional ticks.
    if end == start + 1:
        y = f"v.fpp_cy{start}" if start else "0"
        return f"math.lerp({y},v.fpp_cy{end},t.n-{start})"
    mid = (start + end) // 2
    return f"(t.n<{mid}?{_vertical(start, mid)}:{_vertical(mid, end)})"


def contact_variant(source):
    result = copy.deepcopy(source)
    effect = result["particle_effect"]
    desc, parts = effect["description"], effect["components"]
    if not BASE.fullmatch(desc["identifier"]):
        raise ValueError("Expected an original ocean splash identifier")
    motion = parts["minecraft:particle_motion_parametric"]
    life = parts["minecraft:particle_lifetime_expression"]
    if (life != {"max_lifetime": "v.fpp_life"} or len(motion["relative_position"]) != 3
            or "minecraft:particle_motion_collision" in parts
            or "minecraft:particle_motion_dynamic" in parts):
        raise ValueError("Expected the current parametric splash effect")
    desc["identifier"] += "_contact"
    life["expiration_expression"] = "v.particle_age>=v.fpp_end"
    motion["relative_position"] = [
        _horizontal("x"),
        f"t.n=math.clamp(20*v.particle_age,0,{LIFE});return " + _vertical(0, LIFE) + ";",
        _horizontal("z"),
    ]
    return result


def contact_files(files):
    """Return only extra JSON entries for the dict from export_effects.effects()."""
    extra = {}
    for path, data in files.items():
        if not re.fullmatch(r"particles/ocean_splash(?:_[0-3])?\.json", path):
            continue
        variant = contact_variant(json.loads(data))
        target = path[:-5] + "_contact.json"
        if variant["particle_effect"]["description"]["identifier"] != "fabsphysicspro:" + Path(target).stem:
            raise ValueError("Splash filename and ID disagree")
        if target in files:
            raise FileExistsError(target)
        extra[target] = json.dumps(variant, separators=(",", ":")).encode()
    if len(extra) not in (1, 5) or "particles/ocean_splash_contact.json" not in extra:
        raise ValueError("Incomplete splash effect set")
    return extra


if __name__ == "__main__":
    from export_effects import effects
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="New directory for the additional JSON only")
    parser.add_argument("--local-jar", type=Path, help="Also generate references to the four private sprites")
    args = parser.parse_args()
    entries = contact_files(effects(args.local_jar))
    args.destination.mkdir(parents=True, exist_ok=False)
    for name, content in entries.items():
        target = args.destination / name
        target.parent.mkdir(exist_ok=True)
        with target.open("xb") as stream:
            stream.write(content)
