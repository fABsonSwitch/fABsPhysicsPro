import importlib.util
from pathlib import Path

spec = importlib.util.spec_from_file_location("profile_export", Path(__file__).resolve().parents[1]/"tools/export_profile.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

settings = {module.ALIASES.get(key,key): False if rule is bool else rule[1]
            for fields in module.GROUPS.values() for key,rule in fields.items()}
settings.update(snowChunkSize=1, oceanPuddles=True, oceanParticles2=False, extra=True)
out, report = module.translate(settings)
assert out["snow"]["snowQuality"] == 1
assert out["surface"]["oceanRipples"] is True
assert out["config"]["oceanParticles"] is False
assert report["unmapped"] == ["extra"]
for key, value in (("windPhysics",1), ("blockPhysicsRange",float("nan")), ("snowChunkSize",2),
                   ("snowTrackEntities",0), ("particleSnowOpacity",1.1), ("snowTrackDistance",None)):
    try:
        module.translate({**settings,key:value})
    except ValueError as error:
        assert key in str(error)
    else:
        raise AssertionError(key)
print("Settings aliases, unused fields, ranges and invalid types passed.")
