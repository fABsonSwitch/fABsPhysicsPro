"""Keep the dedicated server build free of client hooks and undeclared gameplay changes."""
import json
from pathlib import Path
import re
import sys

ROOT=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
SRC=ROOT/"src"
HOST="BlockCollapseHost.cpp"
HOOK=re.compile(r"\bLL_\w*HOOK\w*\s*\(|emplaceListener<")
# Calls that change the world, an actor, input or network traffic.
WRITE=re.compile(r"\b(?:destroyBlock|setBlock|removeBlock|spawnResources|setPos|setPosDelta|setVelocity|teleport|applyImpulse|"
                 r"knockback|hurt|setOnFire|addEffect|sendTo|sendToServer|sendNetworkPacket|executeCommand|runCommand)\s*\(|\bmPosDelta\b")

def code(path):
    text=path.read_text(encoding="utf-8")
    return re.sub(r"//[^\n]*|/\*.*?\*/|\"(?:\\.|[^\"\\\n])*\"",lambda m:m[0] if m[0].startswith('"') else " ",text,flags=re.S)

def server_code(text):
    """Drop #ifdef LL_PLAT_C branches. Only the plain forms used here are supported."""
    out,stack=[],[]
    for line in text.splitlines():
        s=line.strip()
        if s.startswith("#if"):
            stack.append({"#ifdef LL_PLAT_C":False,"#ifndef LL_PLAT_C":True}.get(s,None))
        elif s.startswith("#el") and stack:
            if stack[-1] is not None: stack[-1]=not stack[-1]
        elif s.startswith("#endif") and stack: stack.pop()
        elif False not in stack: out.append(line)
    return "\n".join(out)

def reached(path,seen):
    if path in seen: return
    text=seen[path]=server_code(code(path))
    for name in re.findall(r'#include "([^"]+)"',text):
        for base in (path.parent,SRC,ROOT/"include"):
            if (base/name).is_file():
                reached((base/name).resolve(),seen);break

common=(ROOT/"common.lua").read_text(encoding="utf-8")
assert re.search(r'if side == "client" then\s+add_files\("src/client/\*\.cpp"\)\s+end',common),"client sources reach the server"
seen={}
for path in sorted(SRC.glob("*.cpp")): reached(path.resolve(),seen)
assert len(seen)>5
client=[p for p in seen if (SRC/"client").resolve() in p.parents]
assert not client,client
found={p.name for p,text in seen.items() if HOOK.search(text) or WRITE.search(text)}
assert found=={HOST},f"server build can change gameplay in {found-{HOST}}"

# The visual client never writes gameplay state or sends its own traffic.
writers=[(p.name,m[0]) for p in sorted((SRC/"client").glob("*")) if p.suffix in (".cpp",".h") for m in WRITE.finditer(code(p))]
assert not writers,writers

# The packager compares the generated platform with the side it packs.
for side in ("client","server"):
    assert json.loads((ROOT/side/"manifest.json").read_text(encoding="utf-8"))["platform"]=="${modPlatform}",side
tracked=[p for p in ROOT.glob("*/collapse.json")]+list((ROOT/"packs").rglob("collapse.json"))
assert not tracked,"an enabled collapse profile could ship"
package=(ROOT/"tools/Package.ps1").read_text(encoding="utf-8")
assert "collapse.json" not in package and "$manifest.platform -cne $side" in package
assert package.index('if ($side -eq "client") {')<package.index("resource_packs/PhysicsPro/"),"server ZIP could push a pack to players"

schema=(SRC/"PhysicsMenuSchema.h").read_text(encoding="utf-8")
for path in ("/pvpServerCompatibility","/oceanAdjustHitbox"):
    assert re.search(re.escape(path)+r'"[^\n]*toggle\(false\)',schema),path
assert "collapse.json" not in schema
mod=code(SRC/"Mod.cpp")
assert re.search(r"pvpServerCompatibility\s*=\s*false",mod) and re.search(r"oceanAdjustHitbox\s*=\s*false",mod)
print(f"Server isolation passed, {len(seen)} server files, one opt-in gameplay file")
