"""Build a private four-cascade FFT variant from a supplied unmodified Bliss 2.1.2 ZIP."""
import argparse
import hashlib
from io import BytesIO
import math
from pathlib import Path
import re
import struct
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile

import export_bliss as base
import export_ripples as ripples
import foam_mips
import fft_fallback

SIGNATURE = b"fABsPhysicsPro/Bliss-fft-v1"
SHADERS = base.ROOT / "shaders"
FOAM = "assets/physicsmod/textures/ocean/foam.png"
FOAM_HASH = "bfbd35bee79b2d5ecd4eae6b0092fcd89949b6ec7f173742e9cff0491c461ad6"
WATER = "shaders/lib/fpp_fft_water.glsl"
MATERIAL = "shaders/lib/fpp_fft_foam.glsl"
PROPS = "shaders/shaders.properties"


def normalized(degrees):
    if not math.isfinite(degrees):
        raise ValueError("Expected finite wind heading")
    return struct.unpack("<f", struct.pack("<f", degrees % 360.0))[0] % 360.0


def expand(name, n, heading, row=0, controls=(.8, .5), tunable=False):
    if n not in (64, 128, 256):
        raise ValueError("Expected 64, 128 or 256 FFT cells")
    angle = math.radians(normalized(heading))
    tiles = max(1, (n >> row)//16)
    constants = dict(N=n, ROW=row, LAST=n.bit_length()-1, TILES=tiles, TILE_ROWS=tiles*4, SHIFT=33-n.bit_length(), LINES=n*4,
                     GROUPS=n//16, ROWS=n//4, SPEED=1., HEIGHT=1., AREA=1.,
                     COS=math.cos(angle), SIN=math.sin(angle),
                     FOAM_STRENGTH=round(controls[0]*.4375, 10), FOAM_AMOUNT=controls[0], FOAM_OPACITY=controls[1])
    source = (SHADERS / ("fft_" + name)).read_text(encoding="utf-8")
    if tunable:
        # Use the same decoded hundredths as BoatWater. Samples 0 and 1
        # remain the clock, 2 holds motion and 3 holds the foam controls.
        fetch = "texelFetch2D" if name.endswith(".glsl") else "texelFetch"
        motion = f"{fetch}(colortex22,ivec2(2,0),0)"
        foam = f"{fetch}(colortex22,ivec2(3,0),0)"
        constants.update(HEIGHT=motion+".x", AREA=motion+".z", SPEED=motion+".y",
                         FOAM_STRENGTH=f"min({foam}.x*0.4375,0.875)",
                         FOAM_AMOUNT=foam+".x", FOAM_OPACITY=foam+".y")
        if name == "clock.fsh":
            constants["SPEED"] = "motion.y"
            source = sub(source, "#ifdef FPP_TUNABLE", "#define FPP_TUNABLE\n#ifdef FPP_TUNABLE", 1)
        if name == "water.glsl":
            source = "#define FPP_NORMAL_FALLBACK\n" + source
        if name == "surface.csh":
            source = sub(source, "uniform int frameCounter;", "uniform int frameCounter;\nuniform sampler2D colortex22;", 1)
    return re.sub(r"@([A-Z_]+)@", lambda m: str(constants[m[1]]), source)


def sub(text, before, after, count=2):
    if text.count(before) != count:
        raise ValueError("Unexpected water anchor " + before[:45])
    return text.replace(before, after)


def water(text, vertex, waves, foam, paths):
    # Remove the Classic kernel and both wrappers inside the same pass guard.
    begin = text.index("vec3 fppSpectrum(")
    end = text.index("\n}", text.index("vec3 fppOpenWater(vec2 absoluteXZ, int bands)")) + 2
    shader = '#include "/lib/fpp_fft_water.glsl"'
    if foam:
        shader += "\nvarying vec3 fppFftLight;\n"
        shader += "uniform sampler2D lightmap;\n" if vertex else '#include "/lib/fpp_fft_foam.glsl"\n'
    text = text[:begin] + shader + text[end:]
    if vertex:
        text = sub(text, "fppDepth = 0.0;", "fppDepth = 0.0;\n        fppFftPoint=vec2(0.0);", paths)
        text = sub(text, "position += gbufferModelView[1].xyz * fppOpenWater(fppWorld.xz, 13).y;", """
            fppFftPoint=fppWorld.xz-FPP_ORIGIN;
            vec3 fppShift=fppFftVertex(fppFftPoint,fppDepth);
            position+=mat3(gbufferModelView)*fppShift;""", paths)
        if waves:
            text = sub(text, "fppRippleHeight(fppWorld.xz-cameraPosition.xz)",
                       "fppRippleHeight(fppWorld.xz-cameraPosition.xz+fppShift.xz)")
        if foam:
            text = sub(text, "lmtexcoord.zw = lmcoord;", """lmtexcoord.zw = lmcoord;
#ifdef FPP_FFT_FOAM
    fppFftLight=texture2DLod(lightmap,clamp(lmcoord,0.0,1.0),0.0).rgb;
#endif""", paths)
    else:
        pattern = r"vec2 advected;\s+float weight;\s+vec3 slope = fppOpenWater.*?normal = worldToView\(n\);"
        normal = """float weight=fppDepth;
            float fppHistory;
            vec3 n=fppFftNormal(fppFftPoint,weight,fppHistory);
"""
        if waves:
            normal += "            if(fppRippleLayer>0.999 && weight>=0.0) n=fppRippleNormal(fppWorld.xz-cameraPosition.xz,n);\n"
        if foam:
            normal += "            fppCoverage=fppFftCoverage(fppFftPoint,fppHistory,weight);\n"
        text, count = re.subn(pattern, normal + "            normal = worldToView(n);", text, flags=re.S)
        if count != paths:
            raise ValueError("Unexpected number of Bliss normal paths")
        if foam:
            text = base.insert_after(text, r"void main\(\)\s*\{", """
#ifdef FPP_FFT_FOAM
    float fppCoverage=0.0;
#endif
""", 1)
            text = base.insert_after(text, r"gl_FragData\[3\]\.a = clamp\(lightmap.y,0.0,1.0\);", """
#ifdef FPP_FFT_FOAM
    if(fppCoverage>0.0) {
        // The v190b getWaveNormal branch blends the complete lightmap
        // colour into both translucent outputs before fixed-function blending.
        vec4 fppBase=gl_FragData[0];
        vec4 fppWhitecap=vec4(fppFftLight,1.0);
        gl_FragData[0]=mix(gl_FragData[0],fppWhitecap,fppCoverage);
        gl_FragData[1]=mix(gl_FragData[1],fppWhitecap,fppCoverage);
        // Daylight reflections can wash out a lightmap-only crest. Keep
        // the original bubble mask and add reflected light on those pixels
        // only. Convert back to straight alpha for the water blend.
        vec4 fppClock=texelFetch2D(colortex22,ivec2(1,0),0);
        if(fppClock.w>=0.0) {
            float distanceToNoon=abs(fppClock.x-6000.0);
            float day=1.0-smoothstep(5500.0,7700.0,min(distanceToNoon,24000.0-distanceToNoon));
            float c=clamp(fppCoverage,0.0,1.0);
            // Keep the brightest bubbles distinct from the surrounding
            // reflections even at grazing angles. Zero stays transparent.
            float opacity=1.0-(1.0-c)*(1.0-c)*(1.0-c);
            opacity+=0.35*opacity*(1.0-opacity);
            vec3 diffuse=max(Indirect_lighting+Direct_lighting,vec3(0.0))*0.1;
            vec3 lit=max(fppFftLight*8.0,diffuse*2.4);
            float alpha=mix(fppBase.a,1.0,opacity);
            vec3 rgb=mix(fppBase.rgb*fppBase.a,lit,opacity)/max(alpha,1e-6);
            gl_FragData[0]=mix(gl_FragData[0],vec4(rgb,alpha),day);
        }
    }
#endif
""", paths)
    return text


def adapt(src, n, heading, waves=False, foam_jar=None, controls=(.8, .5), wind=False):
    names = src.namelist()
    if len(set(names)) != len(names) or not src.comment.endswith(b"fABsPhysicsPro/Bliss-depth-v2"):
        raise ValueError("Expected an unambiguous depth-enabled base")
    paths = 2 if "shaders/include/horizon/bliss_water.glsl" in names else 1
    if paths == 1 and waves:
        raise ValueError("Ripple relay requires Bliss 3LR")
    props = src.read(PROPS).decode()
    if "CUSTOM_IMAGES" not in props or "fppFft" in props or ("fppRippleA" in props) != waves:
        raise ValueError("Unexpected custom image declarations")
    def render(name, row=0):
        text = expand(name, n, heading, row, controls, wind)
        if wind and name == "clock.fsh":
            return text.replace("#version 400 compatibility", "#version 400 compatibility\n#define FPP_SYNC")
        if wind and row and name == "transform.csh":
            return text.replace("#define FPP_ROW 1", "#define FPP_ROW 1\n#define FPP_WIND")
        return text
    changed = {"shaders/world0/deferred4.fsh": render("clock.fsh")}
    if waves:
        # FFT stores the eased amplitude numerator (2.5 + .35*weather) in Z.
        # Recover the wave-height factor used by the native layer predicate.
        deposit = "shaders/world0/deferred5.csh"
        text = sub(src.read(deposit).decode(), "sea.w==127.0", "sea.w==619.0", 1)
        amplitude = ("6.5*texelFetch(colortex22,ivec2(2,0),0).x*(0.7+0.4*max((sea.z-2.5)/0.35,0.0))"
                     if wind else "6.5*(0.7+0.4*clamp((sea.z-2.5)/0.35,0.0,1.0))")
        changed[deposit] = sub(text, "6.5*sea.z", amplitude, 1)
        helper = "shaders/lib/fpp_ripple_water.glsl"
        changed[helper] = sub(src.read(helper).decode(),
            "return h*smoothstep(0.0,0.035,edge);", "return h;", 1)
        if wind:
            changed[helper] = sub(changed[helper], "return state.z>0.0",
                "return texelFetch2D(colortex22,ivec2(0),0).w==619.0 && state.z>0.0", 1)
    def add(path, content):
        if path in names or path in changed:
            raise ValueError(f"Conflicting FFT shader resource {path}")
        changed[path] = content
    for k, program in enumerate((render("transform.csh", 1), render("transform.csh"), render("surface.csh")),
                                12 if waves else 5):
        stem = f"shaders/world0/deferred{k}."
        if any(name.startswith(stem) for name in names):
            raise ValueError(f"Conflicting deferred pass {k}")
        add(stem+"csh", program)
    tail = 14 if waves else 7
    for suffix, start in (("a", 0), ("b", 4)):
        add(f"shaders/world0/deferred{tail}_{suffix}.csh", render("mips.csh", start))
    span = n - 1 + 2 * (n.bit_length() - 1)
    props += f"""
image.fppFftPyramid = fppFftMip RGBA RGBA16F HALF_FLOAT false false {n//2+2} {4*span}
image.fppFftXZ = none RGBA RGBA32F FLOAT false false {n} {4*n}
image.fppFftY = none RG RG32F FLOAT false false {n} {4*n}
image.fppFftPosition = fppFftOffsets RGBA RGBA16F HALF_FLOAT false false {n+2} {4*(n+2)}
image.fppFftSurface = fppFftNormals RGBA RGBA16F HALF_FLOAT false false {n+2} {4*(n+2)}
"""
    add(WATER, render("water.glsl"))
    if foam_jar:
        with ZipFile(foam_jar) as archive:
            if archive.namelist().count(FOAM) != 1 or archive.getinfo(FOAM).file_size != 3820194:
                raise ValueError("Expected the supplied v190b FFT foam texture")
            image = archive.read(FOAM)
            if hashlib.sha256(image).hexdigest() != FOAM_HASH:
                raise ValueError("Unexpected FFT foam image")
        add("shaders/texture/fpp-fft-foam.png", image)
        add(MATERIAL, render("foam.glsl"))
        add(foam_mips.ENTRY, foam_mips.atlas(image))
        props += foam_mips.BIND
        props += "customTexture.fppFftFoam = texture/fpp-fft-foam.png\n"
    if wind:
        props = sub(props, "size.buffer.colortex22 = 2 1", "size.buffer.colortex22 = 4 1", 1)
        props += "\nimage.fppWindSignal = fppWindHeading RGBA RGBA32F FLOAT false false 5 1\n"
        changed[ripples.RECEIVE] = ripples.wind_receiver(src.read(ripples.RECEIVE).decode(), tunable=True)
    changed[PROPS] = props
    for stage in ("vsh", "fsh"):
        vertex = stage == "vsh"
        entry, program = base.ENTRY + stage, base.PROGRAM + stage
        defines = "\n#define FPP_FFT_VERTEX" if vertex else ""
        if foam_jar:
            defines += "\n#define FPP_FFT_FOAM"
            if wind and not vertex:
                defines += "\n#define FPP_SYNC"
        changed[entry] = sub(src.read(entry).decode(), "#define FPP_DEPTH", "#define FPP_DEPTH"+defines, 1)
        changed[program] = water(src.read(program).decode(), vertex, waves, bool(foam_jar), paths)
        if vertex and wind:
            changed[program] = fft_fallback.bliss_vertex(changed[program], paths)
    return changed


def export(source, destination, origin=(0, 0), heading=122., resolution=256,
           foam_jar=None, ripple_size=None, layer=62, foam_amount=.8, foam_opacity=.5, wind=False):
    if wind and ripple_size is None:
        raise ValueError("Camera wind needs a ripple receiver and its resource pack")
    controls = base.foam_controls(foam_amount, foam_opacity, foam_jar)
    destination = Path(destination)
    heading = normalized(heading)
    if destination.suffix.lower() != ".zip" or destination.exists():
        raise ValueError("Choose an unused ZIP path")
    if len(origin) != 2 or any(type(v) is not int or abs(v) > 30000000 for v in origin):
        raise ValueError("Invalid wave origin")
    if type(resolution) is not int or resolution not in (64,128,256):
        raise ValueError("Unsupported FFT side")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=destination.parent) as folder:
        tmp = Path(folder)/"base.zip"
        if ripple_size is not None:
            ripples.export(source, tmp, origin, simulation=True, size=ripple_size, layer=layer)
        else:
            base.export(Path(source), tmp, origin, depth=True, hull=True)
        result = BytesIO()
        with ZipFile(tmp) as src:
            changed = adapt(src, resolution, heading, ripple_size is not None, foam_jar, controls, wind)
            with ZipFile(result, "w", compression=ZIP_DEFLATED) as out:
                marker = b"FPP-ripples" if ripple_size is not None else b""
                if wind:
                    marker += b"FPP-windFPP-syncFPP-holdFPP-tune1"
                out.comment = marker + struct.pack("<iifI", *origin, heading, resolution) + SIGNATURE
                for path in src.namelist():
                    out.writestr(path, changed.pop(path) if path in changed else src.read(path))
                for path, data in changed.items():
                    out.writestr(path, data)
    data = result.getvalue()
    with destination.open("xb") as output:
        output.write(data)
    return hashlib.sha256(data).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--origin", type=int, nargs=2, default=(0,0))
    parser.add_argument("--wind", action="store_true", help="Sample local client wind via the ripple signal resource pack")
    parser.add_argument("--heading", type=float, default=122.)
    parser.add_argument("--resolution", type=int, choices=(64,128,256), default=256)
    parser.add_argument("--foam-jar", type=Path, help="User's local v190b JAR, private export only")
    parser.add_argument("--ripple-size", type=int, choices=(256,512,1024,2048))
    parser.add_argument("--layer", type=int, default=62)
    base.foam_options(parser)
    args = parser.parse_args()
    print(export(**vars(args)))
