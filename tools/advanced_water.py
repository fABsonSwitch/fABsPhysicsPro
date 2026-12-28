"""Shared private four-cascade FFT passes for known Overworld water adapters."""
from hashlib import sha256
from pathlib import Path
import re
import struct
from zipfile import ZipFile, ZIP_DEFLATED

import export_fft as fft
from export_bliss import ENTRY, foam_controls

FOAM_TEXTURE = "shaders/texture/fpp-fft-foam.png"
VERTEX = """#version 400 compatibility
void main() {
    gl_Position = vec4(2.0 * gl_Vertex.xy - vec2(1.0), 0.0, 1.0);
}
"""


def _features(props):
    """Require custom images without removing any other feature from the pack."""
    for mode in ("optional", "required"):
        pattern = rf"(?m)^([ \t]*iris\.features\.{mode}[ \t]*=[ \t]*)([^\r\n]*)"
        lines = list(re.finditer(pattern, props))
        if len(lines) > 1:
            raise ValueError("Ambiguous Iris feature declarations")
        if lines:
            line = lines[0]
            features = line[2].split()
            if any("#" in s or "\\" in s for s in features):
                raise ValueError("Unsupported Iris feature declaration")
            features = [s for s in features if s != "CUSTOM_IMAGES"]
            if mode == "required":
                features.append("CUSTOM_IMAGES")
            props = props[:line.start()] + (line[1] + " ".join(features) if features else "") + props[line.end():]
        elif mode == "required":
            props += "\niris.features.required = CUSTOM_IMAGES\n"
    return props


def prepare_fft_changes(src, resolution=256, heading=122., foam_jar=None, foam_amount=.8, foam_opacity=.5, *, clock=4):
    """Return shared passes for a verified original ZIP. Caller provides the water program."""
    if type(resolution) is not int or resolution not in (64, 128, 256):
        raise ValueError("Unsupported FFT side")
    if type(clock) is not int or not 1 <= clock <= 96:
        raise ValueError("Expected a numbered deferred clock pass in [1,96]")
    heading = fft.normalized(heading)
    controls = foam_controls(foam_amount, foam_opacity, foam_jar)
    props = src.read(fft.PROPS).decode("utf-8-sig")
    if "fppFft" in props or "colortex22" in props:
        raise ValueError("Reserved FFT resources already in use")
    n = resolution
    span = n - 1 + 2 * (n.bit_length() - 1)
    props = _features(props) + f"""
size.buffer.colortex22 = 2 1
image.fppFftPyramid = fppFftMip RGBA RGBA16F HALF_FLOAT false false {n//2+2} {4*span}
image.fppFftXZ = none RGBA RGBA32F FLOAT false false {n} {4*n}
image.fppFftY = none RG RG32F FLOAT false false {n} {4*n}
image.fppFftPosition = fppFftOffsets RGBA RGBA16F HALF_FLOAT false false {n+2} {4*(n+2)}
image.fppFftSurface = fppFftNormals RGBA RGBA16F HALF_FLOAT false false {n+2} {4*(n+2)}
"""
    names = {name.casefold() for name in src.namelist()}
    passes = [f"shaders/world0/deferred{clock+i}" for i in range(4)]
    reserved = tuple(p+s for p in passes for s in (".", "_"))
    if any(name.startswith(reserved) for name in names):
        raise ValueError("Reserved deferred pass already in use")

    def render(name, row=0):
        return fft.expand(name, n, heading, row, controls).replace("texelFetch2D(", "texelFetch(")

    changed = {
        passes[0]+".vsh": VERTEX,
        passes[0]+".fsh": render("clock.fsh"),
        passes[1]+".csh": render("transform.csh", 1),
        passes[2]+".csh": render("transform.csh"),
        passes[3]+".csh": render("surface.csh"),
        passes[3]+"_a.csh": render("mips.csh"),
        passes[3]+"_b.csh": render("mips.csh", 4),
        fft.WATER: render("water.glsl"),
    }
    if foam_jar:
        with ZipFile(foam_jar) as archive:
            if archive.namelist().count(fft.FOAM) != 1 or archive.getinfo(fft.FOAM).file_size != 3820194:
                raise ValueError("Expected the supplied v190b FFT foam image")
            image = archive.read(fft.FOAM)
        if sha256(image).hexdigest() != fft.FOAM_HASH:
            raise ValueError("Unexpected FFT foam image")
        changed[FOAM_TEXTURE] = image
        changed[fft.foam_mips.ENTRY] = fft.foam_mips.atlas(image)
        props += fft.foam_mips.BIND
        changed[fft.MATERIAL] = render("foam.glsl")
        props += "customTexture.fppFftFoam = texture/fpp-fft-foam.png\n"
    if any(name.casefold() in names for name in changed):
        raise ValueError("Reserved FFT resource already in use")
    changed[fft.PROPS] = props
    return changed


def export_pack(source, destination, profiles, prefix, adapt, *, origin=(0, 0), heading=122., resolution=256,
                foam_jar=None, foam_amount=.8, foam_opacity=.5, clock=4, terrain_adapter=None):
    """adapt(files, defines, ocean, foam) returns wrappers and private water program(s)."""
    import shader_profile

    if len(origin) != 2 or any(type(v) is not int or abs(v) > 30000000 for v in origin):
        raise ValueError("Invalid wave origin")
    heading = fft.normalized(heading)
    destination = Path(destination)
    if destination.suffix.lower() != ".zip" or destination.exists():
        raise ValueError("Choose an unused ZIP path")
    with ZipFile(source) as src:
        files, digest = shader_profile._read(src)
        supported = profiles(files) if callable(profiles) else digest in profiles
        if not supported or shader_profile._tag(src.comment):
            raise ValueError("Expected an original shader with a compatible water layout")
        if any("colortex22" in body or "fppFft" in body for body in files.values()):
            raise ValueError("Reserved FFT texture or binding already used")
        changes = prepare_fft_changes(src, resolution, heading, foam_jar, foam_amount, foam_opacity, clock=clock)
        if terrain_adapter is not None:
            terrain = terrain_adapter(files, changes[fft.PROPS])
            if not terrain.keys() <= files.keys():
                raise ValueError("Expected existing terrain shader entries")
            changes.update(terrain)
        # FPP_CLASSIC_SURFACE is the common native depth bridge marker for both modes.
        defines = f"""
#define FPP_CLASSIC_SURFACE
#define FPP_DEPTH
#define FPP_ORIGIN vec2({origin[0]}.0, {origin[1]}.0)
"""
        ocean = """
uniform sampler2D colortex22;
varying float fppDepth;
#include "/lib/fpp_fft_water.glsl"
"""
        if foam_jar:
            defines += "#define FPP_FFT_FOAM\n"
            ocean += '#ifndef FPP_FFT_VERTEX\n#include "/lib/fpp_fft_foam.glsl"\n#endif\n'
        water = adapt(files, defines, ocean, bool(foam_jar))
        names = {name.casefold() for name in src.namelist()} | {name.casefold() for name in changes}
        for name in water:
            if name not in (ENTRY+"vsh", ENTRY+"fsh") and name.casefold() in names:
                raise ValueError("Private water program already in use")
        for stage in ("vsh", "fsh"):
            wrapper = water[ENTRY+stage]
            if wrapper.count("#define FPP_DEPTH") != 1:
                raise ValueError("Expected exactly one native depth declaration")
            if stage == "vsh":
                water[ENTRY+stage] = wrapper.replace("#define FPP_DEPTH", "#define FPP_DEPTH\n#define FPP_FFT_VERTEX")
        changes.update(water)
        with ZipFile(destination, "x", compression=ZIP_DEFLATED) as dst:
            dst.comment = prefix + struct.pack("<iifI", *origin, heading, resolution) + fft.SIGNATURE
            for name in src.namelist():
                dst.writestr(name, changes.pop(name) if name in changes else src.read(name))
            for name, body in changes.items():
                dst.writestr(name, body)
    return sha256(destination.read_bytes()).hexdigest()
