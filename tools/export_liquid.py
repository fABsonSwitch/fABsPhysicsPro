"""Add opt-in liquid-depth shading to a private generated 3LR Bliss ocean ZIP."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path, PurePosixPath
from zipfile import ZIP_DEFLATED, ZipFile

PREFIX = b"FPP-liquid"
SHADERS = Path(__file__).resolve().parents[1]/"shaders"
PROPERTIES = "shaders/shaders.properties"
PARTICLE = "shaders/lib/fpp_liquid_particle.glsl"
SURFACE = "shaders/lib/fpp_liquid_surface.glsl"
BLISS = "shaders/include/horizon/bliss_water.glsl"
WATER = "shaders/include/horizon/fpp_liquid_water.glsl"
COMPOSITE = "shaders/world0/composite.fsh"
CLEAR = "if (iswater){"
TINTED = "if (iswater && !fppLiquidPixel){"
FILTER = ("shaders/world0/composite.csh","shaders/world0/composite_a.csh")
TERRAIN = "shaders/dimensions/all_translucent.fsh"
REFRACTION = "shaders/dimensions/composite3.fsh"
TRANSMISSION = """uniform sampler2D colortex11;
vec4 fppLiquidTransmission(vec3 worldNormal, vec3 tint, float coverage) {
    vec2 slope=vec2(0.5)+worldNormal.xz/6.0;
    vec4 color=clamp(vec4(tint,coverage),0.0,1.0);
    return vec4(encodeVec2(slope),encodeVec2(color.rg),encodeVec2(color.ba),1.0);
}
"""


def replace(text, old, new, count=1):
    if text.count(old) != count:
        raise ValueError("Unsupported Bliss layout at "+old[:60])
    return text.replace(old,new)


def compatible(comment):
    if comment.startswith(b"FPP-layeredFPP-ripples"):
        comment=comment[len(b"FPP-layered"):]
    if comment.startswith(b"FPP-ripples"):
        comment=comment[len(b"FPP-ripples"):]
        if comment.startswith(b"FPP-wind") and comment.endswith(b"fABsPhysicsPro/Bliss-fft-v1"):
            comment=comment[len(b"FPP-wind"):].removeprefix(b"FPP-sync").removeprefix(b"FPP-holdFPP-tune1").removeprefix(b"FPP-hold")
    return any(comment.endswith(sig) and len(comment)==len(sig)+length
               for sig,length in ((b"fABsPhysicsPro/Bliss-depth-v2",8),(b"fABsPhysicsPro/Bliss-fft-v1",16)))


def check_transmission(src):
    # Check the actual adapter and downstream consumer. A similarly named
    # buffer in another pack may have a different encoding or pass order.
    signatures = (
        (TERRAIN,b"RENDERTARGETS:2,7,11,14",1),
        (TERRAIN,b"encodeVec2(TangentNormal)",2),
        (TERRAIN,b"TangentNormal = n.xz / 6.0 + 0.5;",2),
        ("shaders/world0/composite5.fsh",b"/dimensions/composite3.fsh",1),
        (REFRACTION,b"ApplyDistortion(refractedCoord, tangentNormals",2),
        (REFRACTION,b"texelFetch2D(colortex11,ivec2(gl_FragCoord.xy),0)",2),
        ("shaders/dimensions/composite5.fsh",b"colortex11Format = RGBA16;",1),
    )
    for name,token,count in signatures:
        if name not in src.namelist() or src.read(name).count(token)!=count:
            raise ValueError("Unsupported Bliss liquid transmission layout in "+name)


def legacy_shade(text):
    # Keep all existing lighting, material switches and output bindings in the
    # private pack. Only the extra Overworld copy sees a different depth source.
    text=replace(text,"void hbShadeWater() {","bool fppLiquidPixel;\nvoid hbShadeWater() {")
    text=replace(text,"if(iswater && abs(normals.y) > 0.0)",
                 "if(!fppLiquidPixel && iswater && abs(normals.y) > 0.0)",2)
    # Bliss makes its water black at 1/255 alpha and relies on the depth buffer
    # for absorption. Streams have no scene depth, so keep their own tint.
    text=replace(text,CLEAR,TINTED,2)
    text=replace(text,"void main() {",'#include "/lib/fpp_liquid_surface.glsl"\nvoid main() {')
    text=replace(text,"    hbVisibleLayers(p,bed,front);","""    hbVisibleLayers(p,bed,front);
    vec3 liquidView,liquidNormal;
    float occluder=front.w;
    if(bed.w>0.0 && (occluder<=0.0 || bed.w<occluder)) occluder=bed.w;
    fppLiquidPixel=fppFrontBall(p,hbNativeZ(p,depthtex0),occluder,liquidView,liquidNormal);
    if(fppLiquidPixel) {
        pos=vec4(liquidView,1.0);
        normals_and_materials=vec4(normalize(mat3(gbufferModelViewInverse)*liquidNormal),0);
        isWater=1;
        gcolor=vec4(0.247,0.463,0.894,0.5);
        lightmapCoords=vec2(0.0,15.0/16.0);
    } else {""")
    text=replace(text,"    lightmapCoords=hbLight(front.y);","    lightmapCoords=hbLight(front.y);\n    }")
    return replace(text,"    vec4 shaded=hbShaded;","""    vec4 shaded=hbShaded;
    if(fppLiquidPixel) {
        gl_FragData[0]=vec4(shaded.rgb*shaded.a+(1.0-shaded.a)*base.rgb,
                            shaded.a+(1.0-shaded.a)*base.a);
        return;
    }""")


def shade(text):
    if "colortex11" in text or "gl_FragData[2]" in text:
        raise ValueError("Conflicting horizon transmission target")
    text=legacy_shade(text)
    text=replace(text,"/* RENDERTARGETS:2,7 */","/* RENDERTARGETS:2,7,11 */")
    text=replace(text,"void main() {",TRANSMISSION+"void main() {")
    # The original horizon pass can return early. Preserve *every* texel
    # outside a depth-tested liquid silhouette, including nearer glass.
    text=replace(text,"    hbVisibleLayers(p,bed,front);","""    hbVisibleLayers(p,bed,front);
    gl_FragData[2]=texelFetch(colortex11,p,0);""")
    return replace(text,"    vec4 shaded=hbShaded;","""    vec4 shaded=hbShaded;
#ifdef Refraction
    if(fppLiquidPixel && shaded.a>0.0)
        gl_FragData[2]=fppLiquidTransmission(normals_and_materials.xyz,hbMask.rgb,gcolor.a);
#endif""")


def adapt(src,filtered=False,radius=.075):
    names=src.namelist()
    if (not compatible(src.comment) or len({name.casefold() for name in names})!=len(names)
            or any(k in names for k in (PARTICLE,SURFACE,WATER))
            or any(PurePosixPath(k).is_absolute() or ".." in PurePosixPath(k).parts or "\\" in k
                   or ":" in k for k in names)):
        raise ValueError("Expected an unmodified generated 3LR ocean ZIP")
    def read(path):
        if path not in names:
            raise ValueError("Missing "+path)
        return src.read(path).decode("utf-8")
    props=read(PROPERTIES)
    if "CUSTOM_IMAGES" not in props or "fppLiquid" in props:
        raise ValueError("Missing or conflicting custom image support")
    check_transmission(src)
    composite=replace(read(COMPOSITE),"#version 400 compatibility","#version 430 compatibility")
    changed={
        PROPERTIES: props+"\nimage.fppLiquidDepth = none RED_INTEGER R32I INT true true 1.0 1.0\n",
        COMPOSITE: replace(composite,BLISS[7:],WATER[7:]),
        WATER: shade(read(BLISS)),
        PARTICLE: (SHADERS/"liquid_particle.glsl").read_bytes(),
        SURFACE: (SHADERS/"liquid_surface.glsl").read_bytes()
    }
    if filtered:
        if not .025<=radius<=.25 or any(path in names for path in FILTER):
            raise ValueError("Unsupported smoothing radius or composite compute conflict")
        changed[PROPERTIES]+="image.fppLiquidTemp = none RED_INTEGER R32I INT true true 1.0 1.0\n"
        text=(SHADERS/"liquid_filter.csh").read_text(encoding="utf-8")
        for i,name in enumerate(FILTER):
            origin,target="fppLiquidDepth","fppLiquidTemp"
            if i:
                origin,target=target,origin
            changed[name]=(text.replace("@SOURCE@",origin).replace("@TARGET@",target)
                           .replace("@AXIS@",("0,1","1,0")[i]).replace("@RADIUS@",str(float(radius))))
    for stage,suffix,call in (("VERTEX","vsh","fppReadBall"),("FRAGMENT","fsh","fppStoreBall")):
        flag="FPP_LIQUID_"+stage
        for variant in ("textured","textured_lit"):
            name="shaders/world0/gbuffers_"+variant+"."+suffix
            text=read(name)
            if "#version 430 compatibility" not in text:
                text=replace(text,"#version 120","#version 430 compatibility")
            key='#include "/dimensions/all_particles.'+suffix+'"'
            direction="out" if stage=="VERTEX" else "in"
            aliases=f"#define varying {direction}\n#define texelFetch2D texelFetch\n"
            if stage=="FRAGMENT":
                aliases+="#define texture2DGradARB textureGrad\n"
            changed[name]=replace(text,key,aliases+"#define "+flag+"\n"+key)
        name="shaders/dimensions/all_particles."+suffix
        changed[name]=replace(read(name),"void main() {",f"""#ifdef {flag}
#include "/lib/fpp_liquid_particle.glsl"
#endif
void main() {{
#ifdef {flag}
    {call}();
#endif""")
    return changed


def refresh(src):
    """Update only the liquid shading of a pack that already has this stage."""
    names=src.namelist()
    if (PREFIX not in src.comment[:32] or len({name.casefold() for name in names})!=len(names)
            or any(names.count(k)!=1 for k in (BLISS,WATER,PARTICLE,SURFACE,COMPOSITE))
            or any(PurePosixPath(k).is_absolute() or ".." in PurePosixPath(k).parts or "\\" in k
                   or ":" in k for k in names)):
        raise ValueError("Expected a generated 3LR ZIP with the liquid stage")
    check_transmission(src)
    original=src.read(BLISS).decode("utf-8")
    previous=legacy_shade(original)
    if src.read(WATER).decode("utf-8") not in (previous,previous.replace(TINTED,CLEAR)):
        raise ValueError("Liquid shading is current or was edited")
    return {WATER:shade(original)}


def export(source,destination,filtered=False,radius=.075,update=False):
    source,destination=Path(source),Path(destination)
    if update and (filtered or radius!=.075):
        raise ValueError("An update keeps the existing smoothing")
    if destination.exists() or destination.suffix.lower()!=".zip" or source.resolve()==destination.resolve():
        raise ValueError("Choose a new local ZIP path")
    buf=BytesIO()
    with ZipFile(source) as src:
        changed=refresh(src) if update else adapt(src,filtered,radius)
        with ZipFile(buf,"w",compression=ZIP_DEFLATED) as out:
            out.comment=src.comment if update else PREFIX+src.comment
            for name in src.namelist():
                out.writestr(name,changed.pop(name) if name in changed else src.read(name))
            for name,value in changed.items():
                out.writestr(name,value)
    raw=buf.getvalue()
    destination.parent.mkdir(parents=True,exist_ok=True)
    with destination.open("xb") as stream:
        stream.write(raw)
    return sha256(raw).hexdigest()


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("destination",type=Path)
    parser.add_argument("--filter",dest="filtered",action="store_true",help="Add two optional depth-smoothing passes")
    parser.add_argument("--radius",type=float,default=.075,help="Configured solver particle radius for smoothing")
    parser.add_argument("--update",action="store_true",help="Fix the liquid shading of an already adapted ZIP")
    print(export(**vars(parser.parse_args())))
