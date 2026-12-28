"""Check atlas dimensions, coverage, padding, and effects ZIP inclusion."""
from pathlib import Path
import json
import struct
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile
import zlib

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
import export_effects
import weather_atlas as atlas


def check():
    content=(export_effects.PACK/atlas.ASSET).read_bytes()
    assert content[:8]==b"\x89PNG\r\n\x1a\n"
    offset=8
    chunks={}
    while offset<len(content):
        n,kind=struct.unpack_from(">I4s",content,offset)
        data=content[offset+8:offset+8+n]
        assert struct.unpack_from(">I",content,offset+8+n)[0]==zlib.crc32(kind+data)
        chunks[kind]=data
        offset+=12+n
    assert struct.unpack(">2I5B",chunks[b"IHDR"])==(256,128,8,6,0,0,0)
    pixels=zlib.decompress(chunks[b"IDAT"])
    assert len(pixels)==128*1025
    assert pixels==zlib.decompress(atlas.png()[41:-16])
    for i in range(10):
        total=0
        for y in range(48):
            for x in range(48):
                offset=(48*(i//5)+y)*1025+1+4*(48*(i%5)+x)
                rgba=pixels[offset:offset+4]
                if x<8 or x>=40 or y<8 or y>=40:
                    assert rgba[3]==0
                if 5<=i<=8:
                    assert rgba[:3]==bytes((255,255,255))
                total+=rgba[3]/255.
        if i<5:
            assert abs(total/(4*atlas.LENGTHS[i])-atlas.COVERAGE[i])<.004
        else:
            assert 12<total<100
    root=ROOT/"build"
    root.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=root) as tmp:
        for signals in (False,True):
            path=Path(tmp)/f"effects-{signals}.zip"
            export_effects.export(path,signals=signals)
            with ZipFile(path) as z:
                pixel=z.read("textures/particle/fpp_solid.png")
                assert zlib.decompress(pixel[41:-16])==bytes([0,255,255,255,255])
                for name in z.namelist():
                    if not name.startswith("particles/"): continue
                    texture=json.loads(z.read(name))["particle_effect"]["description"]["basic_render_parameters"]["texture"]
                    assert texture=="textures/particle/particles" or texture+".png" in z.namelist(), (name,texture)
                assert z.testzip() is None and z.read(atlas.ASSET)==content
        for i,jar in enumerate(sys.argv[1:]):
            path=Path(tmp)/f"private-{i}.zip"
            export_effects.export(path,jar=jar,signals=True)
            with ZipFile(path) as z:
                assert z.testzip() is None and z.read(atlas.ASSET)==content
    print("Atlas dimensions, PNG verification, 10 padded sprites, rain coverage, and effects pack combinations passed")


if __name__=="__main__":
    check()
