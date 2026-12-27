"""Additional local explosion spray effects for the Physics Pro particle RP."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import re

from splash_contact import _vertical, contact_variant

LIFE = 41


def blast_files(files):
    output = {}
    for path, raw in files.items():
        if not re.fullmatch(r"particles/ocean_splash(?:_[0-3])?\.json", path):
            continue
        original = json.loads(raw)
        for contact in (False, True):
            obj = contact_variant(original) if contact else deepcopy(original)
            particle = obj["particle_effect"]
            desc = particle["description"]
            base = "fabsphysicspro:" + Path(path).stem
            if desc["identifier"] != base + ("_contact" if contact else ""):
                raise ValueError("Unexpected splash identifier")
            suffix = "_blast_contact" if contact else "_blast"
            desc["identifier"] = base + suffix
            part = particle["components"]
            lifetime = part["minecraft:particle_lifetime_expression"]
            lifetime["expiration_expression"] = "v.particle_age>=v.fpp_end"
            if contact:
                motion = part["minecraft:particle_motion_parametric"]
                motion["relative_position"][1] = (
                    f"t.n=math.clamp(20*v.particle_age,0,{LIFE});return " + _vertical(0,LIFE) + ";"
                )
            dest = path[:-5]+suffix+".json"
            if dest in files:
                raise FileExistsError(dest)
            output[dest] = json.dumps(obj,separators=(",",":")).encode()
    if len(output) not in (2,10) or "particles/ocean_splash_blast.json" not in output:
        raise ValueError("Incomplete explosion effect set")
    return output


if __name__=="__main__":
    from export_effects import effects
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="New output directory for JSON definitions only")
    parser.add_argument("--local-jar", type=Path)
    args = parser.parse_args()
    files = blast_files(effects(args.local_jar))
    args.destination.mkdir(parents=True,exist_ok=False)
    for path, data in files.items():
        out = args.destination/path
        out.parent.mkdir(exist_ok=True)
        with out.open("xb") as stream:
            stream.write(data)
