"""Copy only the v190b mob rule and animation fields into a new local file."""
import argparse
import json
from pathlib import Path


def export(source, destination):
    def load(name):
        path = source / name
        if path.stat().st_size > 16 * 1024 * 1024:
            raise ValueError(name)
        return json.loads(path.read_text(encoding="utf-8-sig"))

    client = load("physics_client_config.json")
    entries = load("physics_mobs_client_config.json")["customizedMobs"]
    animations = load("physics_animations_client_config.json")["customizedAnimations"]
    if not all(isinstance(group, list) and len(group) <= 4096 for group in (entries, animations)):
        raise ValueError("Invalid mob or animation list")
    keys = ("mobSettings", "mobRagdollLimit", "jointBreakForce", "jointBlood")
    payload = {
        "format": "fABsPhysicsPro/mob-rules-v1",
        "client": {key: client[key] for key in keys},
        "mobs": {"customizedMobs": entries},
        "animations": {"customizedAnimations": animations},
        "families": {},
    }
    data = json.dumps(payload, allow_nan=False, indent=2)
    with destination.open("x", encoding="utf-8") as output:
        output.write(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Java config/physicsmod directory")
    parser.add_argument("destination", type=Path, help="New mob-rules.json path")
    args = parser.parse_args()
    export(args.source, args.destination)
