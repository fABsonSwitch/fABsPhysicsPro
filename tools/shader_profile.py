"""Inspect a shader ZIP offline. Report source evidence, never rendering support.

Only Overworld water and shadow entry points are followed. This is a bounded
lexical scan, not an Iris/Arke compiler. Unknown conditionals retain both paths.
"""
import argparse
from hashlib import sha256
import json
from pathlib import PurePosixPath
import re
import struct
import water_api
from zipfile import BadZipFile, ZipFile

from export_complementary import PROFILES as COMPLEMENTARY
from export_makeup import PROFILES as MAKEUP
from export_spooklementary import PROFILES as SPOOKLEMENTARY

# Digest the ordered shader path + NUL + content digest tuples, ignoring ZIP
# timestamps, texture files and packaging. Both layouts were tested locally.
BLISS = {
    "59951ec74ac05977f55b82bfb91eb69bc316a11a84d6fd532c730b7a5fc32349": "bliss-2.1.2-3lr",
    "92e3cfcd1dbf302c7887c80a82b41657c8530a23ebcd478ecd464b3daaddd519": "bliss-2.1.2",
}
PHOTON = {
    "8603840a4d8d06cd4b588cefe1e46732d6f8e2e581a8e73f479bc132e8eba747": "photon-1.4-3lr",
    "6bc1184212150d4ac5932f4f27ee2067b0f568e0784061620bbafbecafef68fa": "photon-1.4",
}
CLASSIC = {"photon": PHOTON, "complementary": COMPLEMENTARY,
           "spooklementary": SPOOKLEMENTARY, "makeup": MAKEUP}
PROGRAMS = {
    water_api.API: (water_api.BRIDGE,) * 2,
    "photon": ("/program/fpp_water.vsh", "/program/fpp_water.fsh"),
    "spooklementary": ("/program/fpp_spooklementary.glsl",) * 2,
    "makeup": ("/common/fpp_makeup_vertex.glsl", "/common/fpp_makeup_fragment.glsl"),
    "complementary": ("/program/fpp_water.glsl",) * 2,
}
PREFIX = {("FPP-"+key).encode("ascii"): key for key in (*CLASSIC, water_api.API)}
TEXT = (".vsh", ".fsh", ".glsl", ".gsh", ".csh", ".properties")
COMMENTS = re.compile(r"/\*.*?(?:\*/|\Z)|//[^\r\n]*", re.S)
V3 = re.compile(r"\bPHYSICS_OCEAN_V3\b", re.ASCII)
API = re.compile(r"\bphysics_ocean(Vertex|Fragment)\s*\(", re.ASCII)
DIRECTIVE = re.compile(r"^\s*#\s*(\w+)\s*(.*)")
STAGES = {"vsh": "VERTEX_SHADER", "gsh": "GEOMETRY_SHADER", "fsh": "FRAGMENT_SHADER"}


def java_family(source):
    """The order matters. v190b looks for these strings before comment removal."""
    if "// Complementary Shaders by EminGT //" in source:
        return "complementary-reimagined"
    if "Complementary Shaders by EminGT" in source:
        return "complementary"
    if "Complementary Reimagined by EminGT" in source:
        return "complementary-reimagined"
    return "other"


def _read(pack):
    if len(pack.infolist()) > 4096:
        raise ValueError("Too many ZIP entries")
    paths, text, size = set(), {}, 0
    for member in pack.infolist():
        path = member.filename
        parts = path.removesuffix("/").split("/")
        if (not path or path != member.orig_filename or ":" in path or "\\" in path or
                any(x in ("", ".", "..") for x in parts) or member.flag_bits & 1 or
                path.rstrip("/").casefold() in paths):
            raise ValueError("Unsafe, encrypted or ambiguous ZIP entry")
        paths.add(path.rstrip("/").casefold())
        if not path.startswith("shaders/") and re.search(
                r"(?:^|/)shaders/(?:world0/)?gbuffers_water\.(?:vsh|gsh|fsh)$", path, re.I):
            raise ValueError("Unexpected or ambiguous shader root")
        if not path.startswith("shaders/") or not path.endswith(TEXT):
            continue
        size += member.file_size
        if member.file_size > 2**21 or size > 32 * 2**20:
            raise ValueError("Shader text exceeds scan budget")
        text[path] = pack.read(member)
    identity = sha256()
    for path in sorted(text):
        identity.update(path.encode() + b"\0" + sha256(text[path]).digest())
    return {k: v.decode("utf-8-sig", errors="replace") for k, v in text.items()}, identity.hexdigest()


def _tag(comment):
    """Recognize the exporter's canonical ZIP metadata. It is not authentication."""
    for mode, suffix, fmt in (("fft", b"fABsPhysicsPro/Bliss-fft-v1", "<iifI"),
                              ("classic", b"fABsPhysicsPro/Bliss-depth-v2", "<ii")):
        if not comment.endswith(suffix):
            continue
        data = comment[:-len(suffix)]
        length = struct.calcsize(fmt)
        if len(data) < length:
            return "invalid"
        prefix, payload = data[:-length], data[-length:]
        x, z, *fft = struct.unpack(fmt, payload)
        if max(abs(x), abs(z)) > 30_000_000 or (fft and
                (not 0 <= fft[0] < 360 or fft[1] not in (64, 128, 256))):
            return "invalid"
        if prefix in PREFIX:
            return mode
        prefix = prefix.removeprefix(b"FPP-replay1").removeprefix(b"FPP-tris-v2").removeprefix(b"FPP-liquid")
        if b"FPP-ripples" in prefix:
            prefix = prefix.removeprefix(b"FPP-layered").removeprefix(b"FPP-ripples")
            if fft and prefix.startswith(b"FPP-wind"):
                prefix = prefix.removeprefix(b"FPP-wind").removeprefix(b"FPP-sync").removeprefix(b"FPP-holdFPP-tune1").removeprefix(b"FPP-hold")
        return "invalid" if prefix else mode
    if comment == b"fABsPhysicsPro/Bliss-depth-v1":
        return "legacy"
    return "invalid" if b"fABsPhysicsPro/" in comment else None


def _condition(kind, expr, flags):
    if kind == "ifndef":
        return not flags[expr] if expr in flags else None
    if kind == "ifdef":
        return flags.get(expr)
    if expr in ("0", "1"):
        return expr == "1"
    match = re.fullmatch(r"(!?)\s*defined\s*(?:\(\s*(\w+)\s*\)|\s+(\w+))", expr)
    if match:
        flag = flags.get(match[2] or match[3])
        if flag is not None:
            return flag != bool(match[1])
    return None


def _scan(files, path, suffix):
    # JcppProcessor supplies V3 while loading the ocean programs. Recognize
    # conventional stage guards in shared includes as well as separate files.
    flags = {name: False for name in STAGES.values()}
    flags["PHYSICS_OCEAN_V3"] = True
    found, families, issues, seen = set(), set(), set(), set()
    guarded = False
    conditional = False
    size = 0

    def visit(name, inherited=False, depth=0):
        nonlocal guarded, conditional, size
        if depth > 40 or len(seen) > 512:
            raise ValueError("Too many nested shader includes")
        if name not in files:
            issues.add("unresolved-include")
            return
        key = (name, tuple(flags.items()), inherited)
        if key in seen:
            return
        seen.add(key)
        source = files[name]
        size += len(source)
        if size > 8 * 2**20:
            raise ValueError("Shader include scan budget exceeded")
        family = java_family(source)
        if family != "other":
            families.add(family)
        clean = COMMENTS.sub("", source)
        stack = []
        active, uncertain = True, inherited
        pending = []

        def flush():
            nonlocal conditional
            code = "\n".join(pending)
            pending.clear()
            for match in API.finditer(code):
                # v190b matches the token even in declarations. Keep that
                # distinction visible so a library stub cannot claim a call.
                prefix = code[max(0, match.start()-90):match.start()]
                decl = re.search(r"\b(?:void|vec[234]|float|PhysicsOceanData)\s+$", prefix)
                if decl:
                    issues.add("api-declaration")
                    continue
                found.add(match[1].lower())
                conditional |= uncertain

        for line in clean.splitlines():
            directive = DIRECTIVE.match(line)
            if not directive:
                if active:
                    guarded |= bool(V3.search(line))
                    pending.append(line)
                continue
            flush()
            kind, expr = directive[1], directive[2].strip()
            if active and V3.search(expr):
                guarded = True
            if kind in ("if", "ifdef", "ifndef"):
                check = _condition(kind, expr, flags)
                stack.append((active, uncertain, check is True, check is None))
                active = active and check is not False
                uncertain |= check is None
            elif kind in ("else", "elif") and stack:
                parent, outer, taken, unknown = stack[-1]
                check = True if kind == "else" else _condition(kind, expr, flags)
                active = parent and not taken and check is not False
                uncertain = outer or unknown or check is None
                stack[-1] = (parent, outer, taken or check is True, unknown or check is None)
            elif kind == "endif" and stack:
                active, uncertain, _, _ = stack.pop()
            elif kind in ("else", "elif", "endif"):
                issues.add("unbalanced-conditional")
            elif active and kind in ("define", "undef") and expr:
                key = expr.split()[0]
                if key in flags and not uncertain:
                    flags[key] = kind == "define"
            elif active and kind == "include":
                quoted = re.fullmatch(r'"([^"]+)"', expr)
                if not quoted:
                    issues.add("unresolved-include")
                    continue
                inc = quoted[1]
                base = PurePosixPath("shaders") if inc.startswith("/") else PurePosixPath(name).parent
                if ".." in inc.split("/") or "\\" in inc or ":" in inc or inc.startswith("//"):
                    issues.add("unresolved-include")
                else:
                    visit(str(base / inc.removeprefix("/")), uncertain, depth+1)
        flush()
        if stack:
            issues.add("unbalanced-conditional")

    visit(path)
    if found and (suffix == "gsh" or found != {STAGES[suffix].split("_")[0].lower()}):
        issues.add("invalid-api-stage")
    return {"calls": sorted(found), "v3_marker": guarded, "conditional": conditional,
            "families": sorted(families), "issues": sorted(issues)}


def inspect_pack(source):
    """Inspect a filesystem ZIP or an in-memory binary file without extracting."""
    with ZipFile(source) as pack:
        files, digest = _read(pack)
        tag = _tag(pack.comment)
        adapter = next((name for prefix,name in PREFIX.items() if pack.comment.startswith(prefix)), None)
        comp = adapter == "complementary"
    root = "shaders/world0/"
    if not any(root + "gbuffers_water." + s in files for s in STAGES):
        root = "shaders/"
    shadow = "shadow" if all(root+"shadow."+s in files for s in ("vsh","fsh")) else "shadow_water"
    families, issues, stages = set(), set(), {}
    for program in ("gbuffers_water", shadow):
        for suffix in STAGES:
            key = program+"."+suffix
            if root+key not in files:
                if program == "gbuffers_water" and suffix != "gsh":
                    issues.add("incomplete-water-program")
                continue
            row = stages[key] = _scan(files, root+key, suffix)
            families.update(row["families"])
            issues.update(row["issues"])
        if (stages.get(program+".fsh", {}).get("calls") and
                not stages.get(program+".vsh", {}).get("calls")):
            issues.add("fragment-without-vertex")
    api = any(row["calls"] for row in stages.values())
    source_family = next((k for k,v in CLASSIC.items() if digest in v), None)
    profile = CLASSIC[source_family][digest] if source_family else BLISS.get(digest)
    entries = [files.get(root+"gbuffers_water."+s,"") for s in ("vsh","fsh")]
    wrappers = all('#include "/dimensions/all_translucent.'+s+'"' in COMMENTS.sub("",body)
                   for s,body in zip(("vsh","fsh"),entries))
    injected = [bool(re.search(r"(?m)^\s*#define\s+FPP_CLASSIC_SURFACE\b", COMMENTS.sub("",entry)))
                for entry in entries]
    if tag or any(injected):
        fft = "shaders/lib/fpp_fft_water.glsl" in files
        mismatch = (fft != (tag == "fft") or
                    fft != bool(re.search(r"(?m)^\s*#define\s+FPP_FFT_VERTEX\b", COMMENTS.sub("",entries[0]))))
        if adapter:
            valid = all('#include "'+path+'"' in COMMENTS.sub("", body)
                        for body,path in zip(entries, PROGRAMS[adapter]))
            if comp:
                valid = valid and api and all(stages.get("gbuffers_water."+s, {}).get("calls") == [call]
                                             for s,call in (("vsh","vertex"),("fsh","fragment")))
            clock = "shaders/world0/deferred4." if fft and adapter != "photon" else "shaders/world0/deferred7."
            valid = valid and clock+"vsh" in files
        else:
            valid = wrappers
            clock = "shaders/world0/deferred4."
        if fft:
            start = 8 if adapter == "photon" else 12 if "shaders/lib/fpp_ripple_water.glsl" in files else 5
            valid = valid and all("shaders/world0/deferred"+str(start+i)+suffix+".csh" in files
                                  for i,suffix in ((0,""),(1,""),(2,""),(2,"_a"),(2,"_b")))
        if (tag == "invalid" or not all(injected) or not valid or mismatch or
                clock+"fsh" not in files or "unresolved-include" in issues):
            issues.add("inconsistent-export-marker")
        elif comp and families.issubset({"complementary-reimagined","complementary"}):
            issues.discard("api-declaration")
            profile = "complementary-adapted-layout"
        elif adapter == "spooklementary" and not api and families.issubset({"complementary-reimagined","complementary"}):
            profile = "spooklementary-adapted-layout"
        elif api or families:
            issues.add("mixed-export")
        else:
            profile = (adapter or "bliss")+"-adapted-layout"
    elif wrappers and not profile:
        issues.add("unverified-bliss-layout")
    if len(families)>1 or (families and wrappers):
        issues.add("conflicting-family-markers")
    if "conflicting-family-markers" in issues or "inconsistent-export-marker" in issues or "mixed-export" in issues:
        family = "ambiguous"
    else:
        family = profile or next(iter(families),"unknown")
    candidate = None
    if not (profile or api or issues or tag or families) and water_api.accepts(files):
        family = water_api.API
        candidate = "water_api.py"
    elif digest in COMPLEMENTARY and api and not (issues or tag):
        candidate = "export_complementary.py"
    elif not (issues or api or tag):
        if digest in BLISS:
            candidate = "export_bliss.py"
        elif source_family and source_family != "complementary":
            candidate = "export_"+source_family+".py"
    return {"family": family, "java_api_calls": api, "export_tag": tag,
            "overworld": stages, "issues": sorted(issues),
            "exporter_candidate": candidate,
            "effect_support": "unverified"}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack")
    try:
        print(json.dumps(inspect_pack(parser.parse_args().pack),indent=2,sort_keys=True))
    except (BadZipFile, OSError, ValueError, NotImplementedError) as error:
        parser.error(str(error))
