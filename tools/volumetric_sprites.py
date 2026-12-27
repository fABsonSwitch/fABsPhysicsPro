"""Generate the 16 normalized optical depth profiles for the CPU smoke renderer."""
import argparse
import math
from pathlib import Path
import struct
import zlib


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag+data))


def atlas():
    rows = []
    for j in range(128):
        row = bytearray([0])
        for i in range(128):
            index = i//32 + 4*(j//32)
            depth = 2**(index/2)/16
            x = 1-abs((i%32)-15.5)/15.5
            y = 1-abs((j%32)-15.5)/15.5
            a = math.expm1(-depth*x*y)/math.expm1(-depth)
            row.extend((255,255,255,round(255*a)))
        rows.append(row)
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">2I5B",128,128,8,6,0,0,0))
            +chunk(b"IDAT",zlib.compress(b"".join(rows),9))+chunk(b"IEND",b""))


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path",type=Path,help="New textures/fpp/volumetric.png")
    args=parser.parse_args()
    with args.path.open("xb") as out:
        out.write(atlas())
