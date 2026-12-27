"""Verify both exporter variants and optionally exercise the resulting GLSL offline."""
from pathlib import Path
from zipfile import ZipFile
import argparse
import sys
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
import export_layered as layer
import export_fft as fft


def gpu_test(z,folder,exe):
    for k in range(5,12):
        (folder / f"step{k}.csh").write_bytes(z.read(layer.program(k)))
    common = "#version 430 compatibility\n#define texelFetch2D texelFetch\n"
    vs = common + z.read(layer.bridge.RECEIVE).decode() + z.read(layer.WATER).decode() + """
void main(){
    fppRippleLayer=fppFindLayer(62.88889);
    vec4 pos=gl_Vertex;
    if(fppReceiveRipple()) pos=vec4(2,2,2,1);
    pos.y+=fppRippleHeight(pos.xz);
    gl_Position=pos;
}
"""
    fs = common + z.read(layer.WATER).decode() + """
void main(){
    gl_FragColor=vec4(fppRippleNormal(vec2(0),vec3(0,1,0)),1);
}
"""
    (folder/"water.vsh").write_text(vs,encoding="utf-8")
    (folder/"water.fsh").write_text(fs,encoding="utf-8")
    subprocess.run([str(exe.resolve()),str(folder)],check=True)


def check(source,gpu):
    with TemporaryDirectory(dir=ROOT/"build") as tmp:
        folder=Path(tmp)
        for is_fft in (False,True):
            base=folder / f"base-{is_fft}.zip"
            out=folder / f"layers-{is_fft}.zip"
            if is_fft:
                fft.export(source,base,origin=(7,-1),resolution=64,ripple_size=256)
            else:
                layer.bridge.export(source,base,origin=(7,-1),simulation=True,size=256)
            layer.export(base,out)
            with ZipFile(base) as original,ZipFile(out) as z:
                assert z.comment==layer.PREFIX+original.comment and z.comment.startswith(b"FPP-layeredFPP-ripples")
                assert z.namelist()==original.namelist() and z.testzip() is None
                props=z.read(layer.bridge.PROPERTIES)
                assert b"false false 4 3" in props and b"false false 1024 3" in props
                assert props.count(b"false false 256 768")==2 and props.count(b"true false 256 768")==1
                assert b"corner.x<0.5 && corner.y<0.5" in z.read(layer.bridge.RECEIVE)
                for k in range(5,12):
                    program=z.read(layer.program(k))
                    assert b"@" not in program
                    if k>=7:
                        assert b"ivec3(16,48,1)" in program and b"p.y+=row*N" in program
                assert z.read(layer.bridge.base.PROGRAM+"vsh").count(b"fppFindLayer(fppWorld.y)")==2
                if is_fft:
                    for k in range(12,15):
                        assert original.read(layer.program(k))==z.read(layer.program(k))
                if gpu:
                    gpu_test(z,folder,gpu)
            for a,b in ((base,out),(out,folder/"bad.zip"),(source,folder/"bad.zip")):
                try:
                    layer.export(a,b)
                except ValueError:
                    continue
                raise AssertionError("Expected incompatible or existing target rejection")
    print("Layered Classic and FFT export guards, image sizes, relay and simulation dispatches passed")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("--gpu",type=Path)
    check(**vars(parser.parse_args()))
