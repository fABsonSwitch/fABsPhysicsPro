"""Upgrade a local 3LR ripple simulation ZIP to the three-layer camera relay."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import re
from zipfile import ZIP_DEFLATED, ZipFile

import export_ripples as bridge

PREFIX = b"FPP-layered"
WATER = "shaders/lib/fpp_ripple_water.glsl"


def helper(name):
    return (bridge.SHADERS / ("layer_" + name)).read_text(encoding="utf-8")


def program(i):
    return f"shaders/world0/deferred{i}.csh"


def replace(text, old, new, count=1):
    if text.count(old) != count:
        raise ValueError("Unexpected ripple shader layout near " + old[:45])
    return text.replace(old, new)


def evolve(text, n, *, batch=True):
    text = replace(text, f"ivec3({n//16},{n//16},1)", f"ivec3({n//16},{3*n//16},1)")
    text = replace(text, "vec2 history(ivec2 p,bool b) {", """int row;
vec2 history(ivec2 p,bool b) {
    p.y+=row*N;""")
    text = replace(text, "void main() {", "void main() {\n    row=int(gl_GlobalInvocationID.y)/N;")
    for col in (0,2):
        text = replace(text, f"imageLoad(fppRippleMeta,ivec2({col},0))",
                      f"imageLoad(fppRippleMeta,ivec2({col},row))")
    text = replace(text, "ivec2 cell=ivec2(gl_GlobalInvocationID.xy);",
                   "ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);\n    ivec2 cell=pixel-ivec2(0,row*N);")
    for image in ("Force","A","B"):
        text = replace(text, "fppRipple"+image+",cell", "fppRipple"+image+",pixel")
    return batch_rows(text) if batch and n == 512 else text


def batch_rows(text):
    """Share one layer schedule across four cells of a 512-square field.

    Each step reads the opposite history buffer. Pixels within a step are
    independent, including when the camera moves by a fractional cell.
    """
    if 'const int N = 512;' not in text or 'const int stageIndex =' not in text:
        raise ValueError("Expected a 512-cell ripple step")
    text = replace(text, 'ivec3(32,96,1)', 'ivec3(32,24,1)')
    text = replace(text, 'row=int(gl_GlobalInvocationID.y)/N;',
                   'row=int(gl_GlobalInvocationID.y)*4/N;')
    before, pixel, after = text.partition('    ivec2 pixel=ivec2(gl_GlobalInvocationID.xy);')
    if not pixel or not after.rstrip().endswith('}') or 'pixel-ivec2(0,row*N)' not in after:
        raise ValueError("Unknown ripple step coordinates")
    body = after.rstrip()[:-1].strip('\n')
    return before + """    for(int offset=0;offset<4;offset++) {
        ivec2 pixel=ivec2(gl_GlobalInvocationID.xy)*ivec2(1,4)+ivec2(0,offset);
""" + '\n'.join('    ' + line if line else '' for line in body.splitlines()) + '\n    }\n}\n'


def water(text):
    text = replace(text, "float h=selector", """
    float slot=clamp(floor(fppRippleLayer+0.5)-1.0,0.0,2.0);
    float guardWidth=0.5/fppRippleSize;
    uv.y=(slot+clamp(uv.y,guardWidth,1.0-guardWidth))/3.0;
    float h=selector""")
    text = replace(text, "bool fppRippleLive(out float selector) {", """
float fppFindLayer(float worldY) {
    for(int i=0;i<3;++i) {
        float selected=texelFetch2D(fppRippleClock,ivec2(3,i),0).x;
        if(abs(worldY-selected-0.888888889)<0.05) return float(i+1);
    }
    return 0.0;
}
bool fppRippleLive(out float selector) {
    int row=int(clamp(floor(fppRippleLayer+0.5)-1.0,0.0,2.0));
""")
    for col in (0,1):
        text = replace(text, f"fppRippleClock,ivec2({col},0)", f"fppRippleClock,ivec2({col},row)")
    return text


def adapt(src):
    if (not src.comment.startswith(b"FPP-ripples") or not src.comment.endswith(
            (b"fABsPhysicsPro/Bliss-depth-v2",b"fABsPhysicsPro/Bliss-fft-v1"))
            or len(set(src.namelist())) != len(src.namelist()) or WATER not in src.namelist()):
        raise ValueError("Expected the original generated ripple simulation ZIP")
    read = lambda path: src.read(path).decode("utf-8")
    props = read(bridge.PROPERTIES)
    deposit = read(program(5))
    match = re.search(r"const int N = (256|512|1024|2048);", deposit)
    if not match:
        raise ValueError("Unsupported ripple source")
    n = int(match[1])
    for name, before, after in (
        ("Inbox","1024 2","1024 3"), ("Meta","3 1","4 3"), ("Force",f"{n} {n+1}",f"{n} {3*n}"),
        ("A",f"{n} {n}",f"{n} {3*n}"), ("B",f"{n} {n}",f"{n} {3*n}")):
        pattern = rf"^image\.fppRipple{name} = .* {before}$"
        props, count = re.subn(pattern, lambda m:m[0][:-len(before)]+after, props, flags=re.M)
        if count != 1:
            raise ValueError("Missing image binding "+name)
    profile = deposit[deposit.index("    float scale=float(N)/64.0;"):deposit.rindex("}")]
    profile = replace(profile,"eventPoint.xz-cameraPosition.xz","eventPoint.xz")
    profile = replace(profile,"imageAtomicAdd(fppRippleForce,ivec2(x,y)",
                      "imageAtomicAdd(fppRippleForce,ivec2(x,y+row*N)")
    vertex = bridge.base.PROGRAM+"vsh"
    vs = replace(read(vertex), """if (abs(fppWorld.y - fppRippleY) < 0.05) {
                fppRippleLayer = 1.0;""", """fppRippleLayer=fppFindLayer(fppWorld.y);
            if(fppRippleLayer>0.5) {""",2)
    changed = {
        bridge.PROPERTIES:props, bridge.RECEIVE:(
            bridge.wind_receiver(helper("receive.glsl"), b"FPP-holdFPP-tune1" in src.comment) if "image.fppWindSignal" in props else helper("receive.glsl")),
        program(5):helper("schedule.csh").replace("@GRID@",str(n)),
        program(6):helper("deposit.csh").replace("@GRID@",str(n)).replace("@PROFILE@",profile),
        WATER:water(read(WATER)),vertex:vs,
    }
    # Advanced Bliss supplies the lightmap for short-lived rain highlights.
    # Retain the latest accepted rain hit per block in a 32x32 rolling grid.
    # The first five columns hold layer state and the simulation clock.
    fragment = bridge.base.PROGRAM+"fsh"
    fs = read(fragment)
    if "if(fppCoverage>0.0) {" in fs:
        changed[bridge.PROPERTIES] = replace(props,
            "fppRippleClock RGBA RGBA32F FLOAT false false 4 3",
            "fppRippleClock RGBA RGBA32F FLOAT false false 1029 3")
        schedule = changed[program(5)]
        for anchor, part in (("if(lane!=0) return;", "clock"), ("float y=fppHeights[slot];", "store")):
            schedule = replace(schedule, anchor, anchor+"\n"+helper("rain_"+part+".glsl").rstrip())
        changed[program(5)] = schedule
        anchor = "if(fppCoverage>0.0) {"
        changed[fragment] = replace(fs, anchor, helper("rain_light.glsl").rstrip()+"\n    "+anchor, 2)
    for i in range(7,12):
        changed[program(i)] = evolve(read(program(i)),n)
    return changed


def export(source, destination):
    destination = Path(destination)
    if destination.suffix.lower() != ".zip" or destination.exists():
        raise ValueError("Expected an unused ZIP destination")
    result = BytesIO()
    with ZipFile(source) as src:
        changed = adapt(src)
        with ZipFile(result,"w",compression=ZIP_DEFLATED) as out:
            out.comment = PREFIX+src.comment
            for name in src.namelist():
                out.writestr(name,changed[name] if name in changed else src.read(name))
    raw = result.getvalue()
    destination.parent.mkdir(exist_ok=True,parents=True)
    with destination.open("xb") as f:
        f.write(raw)
    return sha256(raw).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("destination",type=Path)
    print(export(**vars(parser.parse_args())))
