"""Validate explosion RP appearance and the longer interpolation tree."""
import json
import sys
from pathlib import Path
from test_splash_collision import parse_y

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from blast_effects import LIFE, blast_files
from export_effects import effects


def check(jar=None):
    files=effects(jar)
    source=files.copy()
    extra=blast_files(files)
    assert files==source and len(extra)==(10 if jar else 2)
    try:
        blast_files(files | extra)
    except FileExistsError:
        pass
    else:
        raise AssertionError("Duplicate definitions")
    for name,value in extra.items():
        obj=json.loads(value)["particle_effect"]
        suffix="_blast_contact" if "_blast_contact" in name else "_blast"
        original=json.loads(files[name.replace(suffix,"")])["particle_effect"]
        assert obj["description"]["identifier"] == original["description"]["identifier"]+suffix
        assert obj["description"]["basic_render_parameters"]==original["description"]["basic_render_parameters"]
        components=obj["components"]
        time=components["minecraft:particle_lifetime_expression"]
        assert time["expiration_expression"]=="v.particle_age>=v.fpp_end" and time["max_lifetime"]=="v.fpp_life"
        for k,v in original["components"].items():
            if k not in ("minecraft:particle_lifetime_expression","minecraft:particle_motion_parametric"):
                assert v==components[k]
        if suffix.endswith("contact"):
            x,y,z=components["minecraft:particle_motion_parametric"]["relative_position"]
            assert "v.fpp_ctx" in x and "v.fpp_ctz" in z
            tree,tail=parse_y(y.split("return ")[1])
            assert tail==";"
            values=[(i*i*13)%31 for i in range(LIFE+1)]
            for i in range(LIFE):
                assert tree(i+.25,values)==values[i]*.75+values[i+1]*.25
        else:
            assert components["minecraft:particle_motion_parametric"] == original["components"]["minecraft:particle_motion_parametric"]
    print(len(extra),"blast effects with preserved art and 41-tick contact interpolation passed")


if __name__=="__main__":
    check()
    for jar in sys.argv[1:]:
        check(jar)
