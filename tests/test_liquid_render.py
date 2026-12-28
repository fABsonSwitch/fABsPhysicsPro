"""Validate local ZIP protection, generated shader stages and optional WGL checks."""
import argparse
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
import export_debris as debris
import export_liquid as liquid


def reference(field,vertical):
    result=[]
    for index,center in enumerate(field):
        x,y=index%64,index//64
        size=max(2,min(64,round(64*1.7*.075*.5*center))) if center else 8
        values={}
        for k in range(-size,size+1):
            coord=max(0,min(63,(y if vertical else x)+k))
            depth=field[coord*64+x if vertical else y*64+coord]
            if depth:
                values[k]=depth
        out=0
        if center:
            weights={k:math.exp(-.5*((k/max(1,size/3))**2+((1/d-1/center)/.24)**2))
                     for k,d in values.items()}
            out=sum(values[k]*w for k,w in weights.items())/sum(weights.values())
        elif len(values)>=2:
            a=max((k for k in values if k<0),default=None)
            b=min((k for k in values if k>0),default=None)
            if a and b and len(values)>=3:
                if b-a<=9 and abs(1/values[a]-1/values[b])<.6:
                    out=(b*values[a]-a*values[b])/(b-a)
            elif a and a>=-2:
                out=values[a]
            elif b and b<=2:
                out=values[b]
        result.append(out)
    return result


def fog_probe(consumer):
    # Exercise the generated material test and near blend with completely
    # opaque background fog. The existing readback rejects lost coverage.
    begin=consumer.index("vec4 fppFront = vec4(0.0);")
    end=consumer.index("if (TranslucentShader.a > 0.0){",begin)
    mix=consumer.index("color = color * (1.0 - fppFront.a)",end)
    return """
#define OVERWORLD_SHADER
float nearCoverage(float alpha, bool isWater, int isEyeInWater, float oldCoverage) {
    vec4 data=vec4(0,0,0,alpha);
    vec4 fppWeather=vec4(0,oldCoverage,0,0);
    vec4 TranslucentShader=vec4(0.1,0.1,0.1,1.0);
""" + consumer[begin:end] + """
    vec3 color=vec3(0.0);
""" + consumer[mix:consumer.index(";",mix)+1] + """
    return color.r;
}
bool validFog(float alpha, float coverage) {
    float marker=nearCoverage(alpha,true,0,0.);
    return abs(marker-coverage)<0.0001 &&
        nearCoverage(alpha,false,0,0.)==0. &&
        nearCoverage(alpha,true,1,0.)==0. &&
        nearCoverage(1.,true,0,0.)==0. &&
        nearCoverage(0.,true,0,0.)==0. &&
        abs(nearCoverage(alpha,true,0,0.25)-(coverage+0.25*(1.-coverage)))<0.0001;
}
"""


def gpu_test(z,folder,exe,full):
    def read(path):
        return z.read(path).decode("utf-8").replace("\r","")
    particle=read(liquid.PARTICLE)
    common="#version 430 compatibility\n"
    files={
        "ball.vsh":common+"#define FPP_LIQUID_VERTEX\n"+particle+
            "\nvoid main(){ fppReadBall(); gl_Position=gl_Vertex; }",
        "ball.fsh":common+particle+"\nvoid main(){ fppStoreBall(); gl_FragColor=vec4(1); }",
        "resolve.vsh":common+"void main(){ gl_Position=gl_Vertex; }",
        "resolve.fsh":common+"""
const mat4 gbufferProjectionInverse=mat4(vec4(.4,0,0,0),vec4(0,.4,0,0),vec4(0,0,1,0),vec4(0,0,-1,1));
const vec2 texelSize=vec2(1.0/64.0);
#define RENDER_SCALE vec2(1)
uniform float terrain,other;
"""+read(liquid.SURFACE)+"""
void main(){
    vec3 p,n;
    gl_FragColor=fppFrontBall(ivec2(gl_FragCoord.xy),terrain,other,p,n) ?
        vec4(0.5+0.5*n,1.0) : vec4(0.0);
}
"""
    }
    if full:
        def expand(path,stack=()):
            if path in stack or len(stack)>80:
                raise AssertionError("recursive shader include")
            def include(m):
                target=m[1]
                next_path=("shaders"+target if target.startswith("/") else str(Path(path).parent/target).replace("\\","/"))
                return expand(next_path,stack+(path,))+"\n"
            return re.sub(r'^[ \t]*#include\s+"([^"]+)"',include,read(path),flags=re.M)
        for key in ("composite","gbuffers_textured","gbuffers_textured_lit"):
            for ext in (".vsh",".fsh"):
                name=key+ext
                source=expand("shaders/world0/"+name)
                files[name]=source
        # Exercise the pack's actual distortion calculation on the packed
        # transmission target. Keep proprietary GLSL in the temporary directory.
        consumer=read(liquid.REFRACTION)
        def function(signature):
            begin=consumer.index(signature)
            return consumer[begin:consumer.index("}",begin)+1]+"\n"
        start=consumer.index("vec4 data = texelFetch2D(colortex11")
        stop=consumer.index(";",consumer.index("if(albedo.a < 0.01)",start))+1
        files["transmit.fsh"]=common+"""
#extension GL_EXT_gpu_shader4 : enable
uniform sampler2D colortex11;
#define RENDER_SCALE vec2(1)
"""+function("vec2 decodeVec2(")+function("void ApplyDistortion(")+"""
void main(){
    vec2 uv=gl_FragCoord.xy/vec2(textureSize(colortex11,0));
"""+consumer[start:stop]+"""
    ApplyDistortion(uv,tangentNormals,1.2,false);
    gl_FragColor=vec4(uv,albedo.a,1.0);
}
"""
    for path,name in zip(liquid.FILTER,("vertical.csh","horizontal.csh")):
        files[name]=read(path)
    field=[0.0]*4096
    for i in range(len(field)):
        x,y=i%64,i//64
        if (x-18)**2+(y-23)**2<190 and (x+y*5)%11 and x!=14:
            field[i]=1/(.813+.018*math.sin(i))
        elif (x-31)**2+(y-34)**2<80:
            field[i]=1/2.719
        elif x<=4 and y>59:
            field[i]=1/.049
    (folder/"start.bin").write_bytes(struct.pack("<4096f",*field))
    for path,text in files.items():
        (folder/path).write_text(text,encoding="utf-8")
    subprocess.run([str(exe.resolve()),str(folder)],check=True)
    if full:
        # Validate the bytes before normalization using the nonzero base
        # texture as the old transmission layer. Signal failures by removing
        # color coverage, which the harness checks on every pixel.
        stage=files["composite.fsh"]
        stage=liquid.replace(stage,liquid.ABSORPTION+"void main() {",
                             liquid.ABSORPTION+"vec4 probe11;\nvoid probeMain() {")
        stage=liquid.replace(stage,"gl_FragData[2]=","probe11=",2)
        fog="fppNearLiquid" in stage
        if fog:
            stage=liquid.replace(stage,"gl_FragData[2].a =","probe11.a =")
            assert consumer.count("float liquidAlpha = clamp((data.a - 0.25) * 2.0")==2
        stage=liquid.replace(stage,"texelFetch(colortex11,p,0)","texelFetch(colortex2,p,0)")
        stage+="""
void main() {
    probe11=vec4(-1);
    probeMain();
    gl_FragData[2]=fppLiquidPixel ? probe11 : vec4(0);
    bool valid=all(equal(probe11,texelFetch(colortex2,ivec2(gl_FragCoord.xy),0)));
#ifdef Refraction
    if(fppLiquidPixel) {
        uvec3 stored=uvec3(round(probe11.rgb*65535.0));
        uvec2 slope=uvec2(stored.r&255u,stored.r>>8);
        uvec2 expected=uvec2(floor(127.5+42.5*normals_and_materials.xz));
        uvec4 tint=uvec4(stored.g&255u,stored.g>>8,stored.b&255u,stored.b>>8);
        valid=probe11.a==1.0 && all(lessThanEqual(abs(vec2(slope)-vec2(expected)),vec2(1.0)))
            && all(equal(tint,uvec4(floor(clamp(vec4(fppBehind,0.5),0.0,1.0)*255.0))));
    }
#endif
    if(!valid) gl_FragData[0]=vec4(0);
}
"""
        if fog:
            # The 64x64 scene is entirely inside the full-strength near band.
            stage=liquid.replace(stage,"void probeMain() {",fog_probe(consumer)+"void probeMain() {")
            stage=liquid.replace(stage,"probe11.a==1.0",
                                 "validFog(round(probe11.a*65535.0)/65535.0,clamp(hbShaded.a,0.0,1.0))")
        (folder/"composite.fsh").write_text(stage,encoding="utf-8")
        test=subprocess.run([str(exe.resolve()),str(folder),"--optics"],check=True,stdout=subprocess.PIPE,text=True)
        print(test.stdout,end="")
        if "weakest liquid coverage" in test.stdout:
            print("Instrumented transmission bytes and non-liquid passthrough passed")
        else:
            print("Legacy helper linked the probe only. Rebuild liquid-gpu.cpp for transmission readback.")
    data=struct.unpack("<4096f",(folder/"filtered.bin").read_bytes())
    expected=reference(reference(field,True),False)
    peak=max(abs(a-b) for a,b in zip(data,expected))
    assert peak<.0001 and all(map(math.isfinite,data)),peak
    print(f"4096 bilateral filter samples passed, peak absolute reciprocal-depth error {peak:.7g}")


def rejects(*args,**kw):
    try:
        liquid.export(*args,**kw)
    except ValueError:
        return True
    return False


def update_test(current,folder):
    """Older adapted packs change in one file. Current and edited ones are refused."""
    def variant(name,change,key_to_change=liquid.WATER):
        path=folder/name
        with ZipFile(current) as src, ZipFile(path,"w") as out:
            out.comment=b"FPP-tris-v2"+src.comment
            for key in src.namelist():
                data=src.read(key)
                out.writestr(key,change(data) if key==key_to_change else data)
        return path
    clear,tinted=liquid.CLEAR.encode(),liquid.TINTED.encode()
    with ZipFile(current) as z:
        legacy=liquid.legacy_shade(z.read(liquid.BLISS).decode()).encode()
    for kind,data in (("clear",legacy.replace(tinted,clear)),("tint",legacy)):
        old=variant(kind+".zip",lambda _:data)
        fixed=folder/("fixed-"+kind+".zip")
        liquid.export(old,fixed,update=True)
        with ZipFile(old) as before, ZipFile(fixed) as after, ZipFile(current) as target:
            assert before.comment==after.comment and before.namelist()==after.namelist()
            assert [k for k in after.namelist() if before.read(k)!=after.read(k)]==[liquid.WATER]
            assert after.read(liquid.WATER)==target.read(liquid.WATER)
    edited=variant("edited.zip",lambda _:legacy+b"\n// custom\n")
    bad=variant("bad-layout.zip",lambda data:data.replace(b"colortex11",b"colortex15"),liquid.REFRACTION)
    with ZipFile(bad) as z:
        try:
            liquid.check_transmission(z)
        except ValueError:
            pass
        else:
            raise AssertionError("changed transmission consumer accepted")
    assert rejects(fixed,folder/"twice.zip",update=True) and rejects(edited,folder/"twice.zip",update=True)
    assert rejects(old,folder/"twice.zip",filtered=True,update=True) and rejects(old,old,update=True)
    assert not (folder/"twice.zip").exists()


def check(source,gpu,full,prepared=False):
    root=ROOT/"build"
    root.mkdir(exist_ok=True)
    before=sha256(source.read_bytes()).hexdigest()
    with TemporaryDirectory(dir=root) as tmp:
        folder=Path(tmp)
        if prepared:
            if not gpu or not full:
                raise ValueError("A prepared library test needs --full and --gpu")
            with ZipFile(source) as z:
                assert b"fppNearLiquid" in z.read(liquid.WATER)
                gpu_test(z,folder,gpu,full)
            assert sha256(source.read_bytes()).hexdigest()==before
            print("Prepared liquid fog and weather coverage passed")
            return
        out=folder/"liquid.zip"
        result=liquid.export(source,out)
        assert sha256(out.read_bytes()).hexdigest()==result
        with ZipFile(source) as old, ZipFile(out) as z:
            assert z.comment==liquid.PREFIX+old.comment and z.testzip() is None
            assert set(z.namelist())-set(old.namelist())=={liquid.WATER,liquid.SURFACE,liquid.PARTICLE}
            assert z.read(liquid.BLISS)==old.read(liquid.BLISS)
            for key in old.namelist():
                if key.startswith(("shaders/world-1/","shaders/world1/")) or "ripple" in key or "fft" in key:
                    assert z.read(key)==old.read(key)
            assert z.read(liquid.PROPERTIES).count(b"image.fppLiquidDepth")==1
            lighting=z.read(liquid.WATER)
            assert lighting.count(b"!fppLiquidPixel && iswater")==2
            assert b"fppFrontBall(p,hbNativeZ(p,depthtex0),occluder" in lighting
            assert z.read(liquid.BLISS)==old.read(liquid.BLISS)
            for suffix in ("vsh","fsh"):
                for variant in ("textured","textured_lit"):
                    assert b"FPP_LIQUID_" in z.read("shaders/world0/gbuffers_"+variant+"."+suffix)
            assert lighting.count(liquid.DRY.encode())==2 and liquid.TINTED.encode() not in lighting and liquid.CLEAR.encode() not in lighting
            assert lighting.count(b"RENDERTARGETS:2,7,11")==1
            assert lighting.count(b"gl_FragData[2]=")==2
            assert lighting.index(b"gl_FragData[2]=texelFetch(colortex11,p,0)")<lighting.index(b"if(front.w<=0.0)")
            assert b"if(fppLiquidPixel && shaded.a>0.0)" in lighting
            assert z.read(liquid.TERRAIN)==old.read(liquid.TERRAIN)
            assert z.read(liquid.REFRACTION)==old.read(liquid.REFRACTION)
            assert z.read(liquid.BLISS).count(liquid.CLEAR.encode())==2
        update_test(out,folder)
        smooth=folder/"smooth.zip"
        liquid.export(source,smooth,filtered=True)
        with ZipFile(smooth) as z:
            assert all(key in z.namelist() for key in liquid.FILTER)
            assert z.read(liquid.PROPERTIES).count(b"image.fppLiquidTemp")==1
        if gpu:
            # Installed packs add triangle decoding after the liquid stage.
            final=folder/"final.zip"
            debris.export(smooth,final)
            with ZipFile(final) as z:
                gpu_test(z,folder,gpu,full)
        for src,dst in ((source,source),(source,out),(out,folder/"again.zip"),(source,folder/"bad.txt")):
            try:
                liquid.export(src,dst)
                raise AssertionError("unsafe overwrite or unsupported ZIP accepted")
            except ValueError:
                pass
        assert sha256(source.read_bytes()).hexdigest()==before
        assert sha256(out.read_bytes()).hexdigest()==result
        assert not (folder/"again.zip").exists()
    rp=json.loads((ROOT/"packs/PhysicsPro/particles/liquid_surface.json").read_text())["particle_effect"]
    assert rp["description"]["identifier"]=="fabsphysicspro:liquid_surface"
    components=rp["components"]
    assert components["minecraft:particle_appearance_billboard"]["uv"]["uv"]==["v.fpp_lcode*2",1728]
    assert components["minecraft:particle_lifetime_expression"]["max_lifetime"]==.05
    assert components["minecraft:particle_appearance_tinting"]["color"]==[f"{x}/255" for x in (106,177,219,64)]
    print("ZIP protection, stage, carrier and tag checks passed")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("--gpu",type=Path)
    parser.add_argument("--full",action="store_true")
    parser.add_argument("--prepared",action="store_true",help="Check the complete local Bliss 3LR library ZIP")
    check(**vars(parser.parse_args()))
