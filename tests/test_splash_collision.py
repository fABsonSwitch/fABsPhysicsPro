"""Exercise additive RP generation and sample the actual generated vertical branches."""
import copy
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from export_effects import effects
from splash_contact import contact_files, contact_variant, LIFE


def parse_y(expr):
    # Narrow parser for the generated expression. Return its executable interpolation tree.
    branch = re.match(r"\(t\.n<(\d+)\?", expr)
    if branch:
        mid = int(branch[1])
        left, tail = parse_y(expr[branch.end():])
        assert tail.startswith(":")
        right, tail = parse_y(tail[1:])
        assert tail.startswith(")")
        return (lambda t, y: (left if t < mid else right)(t, y)), tail[1:]
    leaf = re.match(r"math\.lerp\((0|v\.fpp_cy\d+),v\.fpp_cy(\d+),t\.n-(\d+)\)", expr)
    assert leaf
    start, end = int(leaf[3]), int(leaf[2])
    assert end == start + 1
    assert leaf[1] == ("v.fpp_cy" + str(start) if start else "0")
    return (lambda t, y: y[start] + (y[end] - y[start]) * (t - start)), expr[leaf.end():]


def reject(fn, error):
    try:
        fn()
    except error:
        return
    raise AssertionError(f"Expected {error.__name__}")


def check(jar=None):
    files = effects(jar)
    before = dict(files)
    variants = contact_files(files)
    assert before == files and len(variants) == (5 if jar else 1)
    reject(lambda: contact_files(files | variants), FileExistsError)
    for name, data in variants.items():
        assert name.endswith("_contact.json")
        source = json.loads(files[name.replace("_contact", "")])
        result = json.loads(data)
        assert contact_variant(source) == result
        reject(lambda: contact_variant(result), ValueError)
        edited = copy.deepcopy(result)
        part = edited["particle_effect"]
        desc = part["description"]
        assert desc["identifier"] == "fabsphysicspro:" + Path(name).stem
        desc["identifier"] = desc["identifier"].removesuffix("_contact")
        parts = part["components"]
        life = parts["minecraft:particle_lifetime_expression"]
        assert life.pop("expiration_expression") == "v.particle_age>=v.fpp_end"
        motion = parts["minecraft:particle_motion_parametric"]
        x, y, z = motion["relative_position"]
        assert x.replace("x", "z") == z and "math.clamp(t.n-v.fpp_ctx+1,0,1)" in x
        assert y.startswith(f"t.n=math.clamp(20*v.particle_age,0,{LIFE});return ")
        interp, tail = parse_y(y.split("return ")[1])
        assert tail == ";"
        values = [(i*i*17) % 29 for i in range(LIFE + 1)]
        for tick in range(LIFE):
            for fraction in (0, .125, .75, 1):
                expected = values[tick] + fraction * (values[tick+1] - values[tick])
                assert interp(tick + fraction, values) == expected
        original = source["particle_effect"]["components"]
        motion["relative_position"] = original["minecraft:particle_motion_parametric"]["relative_position"]
        assert edited == source
    print(f"Validated {len(variants)} splash contact variants and {LIFE} vertical segments")


if __name__ == "__main__":
    check()
    for path in sys.argv[1:]:
        check(path)
