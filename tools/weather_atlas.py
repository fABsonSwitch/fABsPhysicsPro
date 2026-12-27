"""Original deterministic, padded particle atlas for the native weather batch."""
from math import atan2, cos, hypot
from pathlib import Path
import struct
import zlib

ASSET = "textures/fpp/precipitation.png"
WIDTH, HEIGHT = 256, 128
LENGTHS = (15, 7, 5, 9, 10)
COVERAGE = (.737, .226, .316, .243, .606)


def sprite(index, x, y):
    # Coordinates are in half-source-texel units, centered on a 32x32 cell.
    if index < 5:
        t = x/LENGTHS[index]
        rgb = ((68,101,193), (70,103,195), (60,92,184), (71,104,195), (65,96,188))[index]
        if abs(t) >= 1:
            return rgb, 0.
        across = .88 if abs(y) < 1 else .12 if abs(y) < 2 else 0.
        return rgb, COVERAGE[index]*across*(1. + .27*t)
    r = hypot(x, y)
    if index == 9:
        return (172,152,115), max(0., min(1., 2.68-r + .2*cos(3*atan2(y,x))))
    a = atan2(y,x)
    if index == 5:
        radius = 2.25
    elif index == 6:
        radius = 3.65 + 2.65*max(0., cos(6*a))
    elif index == 7:
        radius = 3.25 + 2.6*max(0., cos(4*a))
    else:
        radius = 3.6 + 2.65*max(0., cos(8*a))
    return (255,255,255), max(0., min(1., radius+.5-r))


def png():
    # Pack a transparent gutter around every tile. RGB remains defined even
    # at zero coverage, avoiding dark outlines during bilinear filtering.
    pixels = bytearray((WIDTH*4+1)*HEIGHT)
    for idx in range(10):
        for y in range(48):
            for x in range(48):
                rgb, alpha = sprite(idx, x-23.5, y-23.5)
                offset = (48*(idx//5)+y)*(WIDTH*4+1)+1+(48*(idx%5)+x)*4
                pixels[offset:offset+4] = bytes((*rgb, round(alpha*255)))
    def chunk(name, data):
        return struct.pack(">I", len(data))+name+data+struct.pack(">I", zlib.crc32(name+data))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">2I5B",WIDTH,HEIGHT,8,6,0,0,0))+
            chunk(b"IDAT", zlib.compress(bytes(pixels), 9))+chunk(b"IEND",b""))


if __name__ == "__main__":
    target = Path(__file__).resolve().parents[1]/"packs/PhysicsPro"/ASSET
    target.parent.mkdir(exist_ok=True, parents=True)
    with target.open("xb") as file:
        file.write(png())
