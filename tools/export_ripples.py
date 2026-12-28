"""Private, experimental Iris/Arke ripple bridge over a supplied Bliss 3LR ZIP."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile

import export_bliss as base


SHADERS = base.ROOT / "shaders"
PROPERTIES = "shaders/shaders.properties"
PARTICLES = "shaders/dimensions/all_particles.vsh"
FINAL = "shaders/dimensions/final.fsh"
RECEIVE = "shaders/lib/fpp_ripple_receive.glsl"
MARKERS = "FPP_RIPPLE_MARKERS"


def wind_receiver(text, tunable=False):
    entry = "bool fppReceiveRipple() {"
    if text.count(entry) != 1:
        raise ValueError("Unknown particle receiver")
    result = text.replace(entry, """layout(rgba32f) uniform writeonly image2D fppWindSignal;
bool fppReceiveRipple() {
    vec4 tag=floor(gl_Color*255.0+0.5);
    bool syncTag=tag.r==251.0 && tag.g==140.0 && tag.b>=128.0 && (tag.a==252.0 || tag.a==253.0 || (tag.a==251.0 && tag.b==128.0));
    if (syncTag || all(equal(tag,vec4(251,139,243,253)))) {
        vec2 uv=gl_MultiTexCoord0.xy*2048.0;
        vec2 q=floor(uv+0.5);
        vec2 tile=floor(q*0.5);
        if(any(lessThan(tile,vec2(0))) || any(greaterThan(tile,vec2(1023))) ||
           any(greaterThan(abs(uv-q),vec2(0.16)))) return false;
        if(all(equal(q,tile*2.0))) {
            float value=tile.x+1024.0*tile.y;
            if(syncTag) {
                float seconds=value/256.0+(tag.b-128.0)*4096.0;
                imageStore(fppWindSignal,ivec2(1,0),vec4(seconds,float(frameCounter),tag.a-252.0,732.0));
            } else {
                float angle=value*(360.0/1048576.0);
                imageStore(fppWindSignal,ivec2(0),vec4(angle,float(frameCounter),0.0,731.0));
            }
        }
        return true;
    }""")

    if tunable:
        decoder = (SHADERS / "ocean_packets.glsl").read_text(encoding="utf-8")
        body = (SHADERS / "ocean_receive.glsl").read_text(encoding="utf-8")
        result = once(result, entry, decoder + entry + "\n" + body)
    return result


def helper(name):
    return (SHADERS / ("ripple_" + name)).read_text(encoding="utf-8")


def once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Expected one shader anchor {old!r}")
    return text.replace(old, new)


def add_simulation(src, changed, size, layer):
    if size not in (256,512,1024,2048) or not isinstance(layer, int) or not -64 <= layer < 320:
        raise ValueError("Expected a supported grid and water block Y")
    def expand(text):
        return text.replace("@GRID@", str(size)).replace("@GROUPS@",str(size//16)).replace("@LAYER@",f"{layer}.0")
    changed[PROPERTIES] += f"""
image.fppRippleSeen = none RGBA RGBA32F FLOAT false false 1024 1
image.fppRippleForce = none RED_INTEGER R32I INT true false {size} {size+1}
image.fppRippleMeta = fppRippleClock RGBA RGBA32F FLOAT false false 3 1
image.fppRippleA = fppRippleFirst RG RG16F HALF_FLOAT false false {size} {size}
image.fppRippleB = fppRippleSecond RG RG16F HALF_FLOAT false false {size} {size}
"""
    stages = [helper("deposit.csh"), helper("schedule.csh")]
    stages.extend(helper("evolve.csh").replace("@STAGE@", str(i)) for i in range(5))
    for n, text in enumerate(stages, 5):
        path = f"shaders/world0/deferred{n}."
        if any(name.startswith(path) for name in src.namelist()):
            raise ValueError("Conflicting deferred program " + path)
        changed[path+"csh"] = expand(text)
    water = "shaders/lib/fpp_ripple_water.glsl"
    if water in src.namelist():
        raise ValueError("Conflicting water helper")
    changed[water] = expand(helper("water.glsl"))
    for stage in ("vsh", "fsh"):
        path = base.PROGRAM + stage
        text = src.read(path).decode("utf-8")
        text = once(text, "uniform sampler2D colortex22;", 'uniform sampler2D colortex22;\n#include "/lib/fpp_ripple_water.glsl"')
        if stage == "vsh":
            text = text.replace("fppDepth = 0.0;", "fppDepth = 0.0;\n        fppRippleLayer = 0.0;")
            anchor = "position += gbufferModelView[1].xyz * fppOpenWater(fppWorld.xz, 13).y;"
            if text.count(anchor) != 2:
                raise ValueError("Unexpected 3LR water vertex paths")
            text = text.replace(anchor, anchor+"""
            if (abs(fppWorld.y - fppRippleY) < 0.05) {
                fppRippleLayer = 1.0;
                position += gbufferModelView[1].xyz * fppRippleHeight(fppWorld.xz-cameraPosition.xz);
            }""")
        else:
            anchor="vec3 n = normalize(vec3(slope.x, 1.4, slope.z));"
            if text.count(anchor)!=2:
                raise ValueError("Unexpected 3LR water fragment paths")
            text=text.replace(anchor,anchor+"""
            if (fppRippleLayer>0.999 && weight>=0.0) n=fppRippleNormal(fppWorld.xz-cameraPosition.xz,n);""")
        changed[path]=text


def adapt(src, simulation=False, size=2048, layer=62):
    names = src.namelist()
    if len(set(names)) != len(names) or RECEIVE in names or "shaders/include/horizon/bliss_water.glsl" not in names:
        raise ValueError("Expected a clean 3LR base export with unique entries")
    if not src.comment.endswith(b"fABsPhysicsPro/Bliss-depth-v2"):
        raise ValueError("Expected the depth-enabled Classic export")
    read = lambda path: src.read(path).decode("utf-8")
    props = read(PROPERTIES)
    if "fppRipple" in props or "CUSTOM_IMAGES" not in props:
        raise ValueError("Missing or conflicting custom image declaration")
    changed = {
        PROPERTIES: props + "\nimage.fppRippleInbox = fppRippleEvents RGBA RGBA32F FLOAT false false 1024 2\n",
        RECEIVE: helper("receive.glsl"),
    }
    for variant in ("textured", "textured_lit"):
        path = f"shaders/world0/gbuffers_{variant}.vsh"
        text = once(read(path), "#version 120", "#version 430 compatibility")
        anchor = '#include "/dimensions/all_particles.vsh"'
        changed[path] = once(text, anchor, "#define " + MARKERS + "\n" + anchor)
    particle = read(PARTICLES)
    changed[PARTICLES] = once(particle, "void main() {", """#ifdef FPP_RIPPLE_MARKERS
#include "/lib/fpp_ripple_receive.glsl"
#endif
void main() {
#ifdef FPP_RIPPLE_MARKERS
    if (fppReceiveRipple()) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
#endif
""")
    if not simulation:
        final = once(read(FINAL), "void main() {", helper("probe.glsl") + "\nvoid main() {")
        changed[FINAL] = once(final, "gl_FragColor.rgb = COLOR;", "gl_FragColor.rgb = fppReceipt(COLOR);")
    if simulation:
        add_simulation(src, changed, size, layer)
    return changed


def export(source, destination, origin=(0, 0), detail=1., foam_jar=None, simulation=False, size=2048, layer=62,
           foam_amount=.8, foam_opacity=.5):
    destination = Path(destination)
    if destination.suffix.lower() != ".zip" or destination.exists():
        raise ValueError("Choose a new, unused ZIP destination")
    destination.parent.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory(dir=destination.parent) as folder:
        classic = Path(folder) / "classic.zip"
        base.export(Path(source), classic, origin, detail, depth=True, hull=True, foam_jar=foam_jar,
                    foam_amount=foam_amount, foam_opacity=foam_opacity)
        result = BytesIO()
        with ZipFile(classic) as src:
            changed = adapt(src, simulation, size, layer)
            with ZipFile(result, "w", compression=ZIP_DEFLATED) as out:
                out.comment = b"FPP-ripples" + src.comment
                for path in src.namelist():
                    out.writestr(path, changed.pop(path) if path in changed else src.read(path))
                for path, data in changed.items():
                    out.writestr(path, data)
    data = result.getvalue()
    with destination.open("xb") as target:
        target.write(data)
    return sha256(data).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0, 0))
    parser.add_argument("--detail", type=float, default=1.)
    parser.add_argument("--foam-jar", type=Path)
    parser.add_argument("--simulation", action="store_true")
    parser.add_argument("--size", type=int, choices=(256,512,1024,2048), default=2048)
    parser.add_argument("--layer", type=int, default=62, help="Water block Y, below the 8/9 surface offset")
    base.foam_options(parser)
    args = parser.parse_args()
    print(export(args.source, args.destination, args.origin, args.detail, args.foam_jar,
                 args.simulation, args.size, args.layer, args.foam_amount, args.foam_opacity))
