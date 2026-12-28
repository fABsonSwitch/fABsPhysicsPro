"""Preserve nearby particle coverage when Bliss 3LR composites distant clouds."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path, PurePosixPath
import re
from zipfile import ZIP_DEFLATED, ZipFile

PARTICLES = "shaders/dimensions/fpp_debris_particles.fsh"
PASS = "shaders/dimensions/composite3.fsh"
LIQUID = "shaders/include/horizon/fpp_liquid_water.glsl"
DIGESTS = {
    PARTICLES: "3c44a1c899a1f14765a5d45f988e7bc5e27fb0378e6835b11446b56bf92a4011",
    PASS: "b0628875b1385a40d9bc05af5f08a4e17fc2c25325e04ad796775224c6dd09ab",
}


def adapt(src):
    """Return the two modified entries. Only the exact supplied 3LR layout is supported."""
    names = src.namelist()
    if (len({name.casefold() for name in names}) != len(names) or
            any(PurePosixPath(name).is_absolute() or ".." in PurePosixPath(name).parts or
                "\\" in name or ":" in name for name in names) or
            any(entry.flag_bits & 1 for entry in src.infolist())):
        raise ValueError("Unsupported ZIP layout")
    changed = {}
    for path, digest in DIGESTS.items():
        if path not in names or src.getinfo(path).file_size > 65536:
            raise ValueError("Missing or incompatible 3LR shader")
        raw = src.read(path).replace(b"\r\n", b"\n")
        if sha256(raw).hexdigest() != digest:
            raise ValueError("Expected the supported 3LR particle and fog stages")
        changed[path] = raw
    # Reuse the spare red component of the cleared weather buffer. Its alpha
    # accumulates coverage in the same order as the forward colour buffer.
    # Subtract the marker from the weather alpha before computing rain bloom.
    end = b"gl_FragData[0].rgb *= 0.1;"
    if changed[PARTICLES].count(end) != 1:
        raise ValueError("Unsupported particle output")
    changed[PARTICLES] = changed[PARTICLES].replace(end, end+b"""
#if defined OVERWORLD_SHADER && defined PARTICLES && !defined LINES
    ivec2 fppAtlas = textureSize(texture, 0);
    bool fppNear = fppAtlas == ivec2(256,288) || fppAtlas == ivec2(128,128);
    if(fppNear) {
        float coverage = gl_FragData[0].a;
        float closeWeight = 1.0 - smoothstep(16.0, 48.0, length(feetPlayerPos));
        gl_FragData[1] = vec4(1.0, closeWeight, 0.0, coverage);
    } else {
        gl_FragData[1].rgb = vec3(0.0);
    }
#endif""")
    # Particle quads test scene depth but leave the background depth intact.
    # Composite their near contribution after the volumetric pass. Preserve
    # the original path for wet cameras, other dimensions and unmarked pixels.
    stage = changed[PASS]
    early = b"if (TranslucentShader.a > 0.0){"
    late = b"color += vl.rgb;"
    rain = b"texture2D(colortex9,texcoord).a"
    if any(stage.count(marker) != 2 for marker in (early, late, rain)):
        raise ValueError("Unsupported fog composite")
    stage = stage.replace(early,b"""
    vec4 fppWeather = texture2D(colortex9,texcoord);
    vec4 fppFront = vec4(0.0);
    #ifdef OVERWORLD_SHADER
        if(isEyeInWater == 0 && fppWeather.g > 0.0 && TranslucentShader.a > 0.0) {
            float a = min(fppWeather.g, TranslucentShader.a);
            fppFront = vec4(TranslucentShader.rgb * (a / TranslucentShader.a), a);
            TranslucentShader = (TranslucentShader - fppFront) / max(1.0-a, 0.00001);
        }
    #endif
    """+early)
    stage = stage.replace(late,late+b"""
    color = color * (1.0 - fppFront.a) + fppFront.rgb * 10.0;""")
    if LIQUID in names:
        # The depth-tested stream is a forward layer too. Its particles
        # discard before the regular particle mask is drawn. Reserve an
        # interior range of the unblended transmission alpha (clear 0,
        # native material 1), leaving refraction RGB and rain untouched.
        water = src.read(LIQUID)
        start = b"        gl_FragData[0]=vec4(shaded.rgb*shaded.a+(1.0-shaded.a)*base.rgb,"
        if (water.count(start) != 1 or b"RENDERTARGETS:2,7,11" not in water or
                b"fppLiquidPixel=fppFrontBall(" not in water):
            raise ValueError("Unsupported liquid fog layout")
        changed[LIQUID] = water.replace(start, b"""
        float fppNearLiquid = 1.0 - smoothstep(16.0, 48.0, length(liquidView));
        gl_FragData[2].a = 0.25 + 0.5 * clamp(shaded.a,0.0,1.0) * fppNearLiquid;
""" + start)
        # Those RGB bytes hold the terrain transmission through the stream.
        # The pack ignores them as a tint because the stream counts as water.
        weather = b"    vec4 fppWeather = texture2D(colortex9,texcoord);"
        if stage.count(weather) != 2 or b"vec3 fppBehind;" not in water:
            raise ValueError("Unsupported liquid absorption layout")
        stage = stage.replace(weather, b"""#ifdef Refraction
    if(isEyeInWater == 0 && isWater && data.a >= 0.249 && data.a <= 0.751) color *= albedo.rgb;
#endif
""" + weather)
        flag = b"if(isEyeInWater == 0 && fppWeather.g > 0.0"
        stage = stage.replace(flag, b"""
        if(isWater && data.a >= 0.249 && data.a <= 0.751) {
            float liquidAlpha = clamp((data.a - 0.25) * 2.0,0.0,1.0);
            fppWeather.g = liquidAlpha + (1.0-liquidAlpha)*fppWeather.g;
        }
        """ + flag)
    changed[PASS] = stage.replace(rain, b"fppWeather.a - fppWeather.r")
    return changed


def export(source, destination):
    source, destination = Path(source), Path(destination)
    if destination.exists() or destination.suffix.lower() != ".zip" or source.resolve() == destination.resolve():
        raise ValueError("Choose a new output ZIP")
    buf = BytesIO()
    with ZipFile(source) as src:
        changed = adapt(src)
        with ZipFile(buf, "w", compression=ZIP_DEFLATED) as out:
            out.comment = src.comment
            for name in src.namelist():
                out.writestr(name, changed[name] if name in changed else src.read(name))
    raw = buf.getvalue()
    destination.parent.mkdir(parents=True, exist_ok=True)
    with destination.open("xb") as stream:
        stream.write(raw)
    return sha256(raw).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    print(export(**vars(parser.parse_args())))
