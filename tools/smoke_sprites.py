"""Create the original Bedrock smoke mask atlas, never replacing a file."""
import argparse
import math
from pathlib import Path
import random
import struct
import zlib


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind+data))


def atlas():
    rows = [bytearray(128*4) for _ in range(128)]
    for shape in range(4):
        rng = random.Random(633 + shape)
        lobes = [(rng.uniform(-.36,.36), rng.uniform(-.34,.34), rng.uniform(.35,.57)) for _ in range(8)]
        for j in range(16):
            for i in range(16):
                x, y = (i-7.5)/8, (j-7.5)/8
                mask = max([1-math.hypot(x,y)/.77] +
                           [1-math.hypot(x-dx,y-dy)/r for dx,dy,r in lobes])
                mask = min(1.,max(0.,mask*1.5 + rng.uniform(-.10,.10)))
                if i in (0,15) or j in (0,15):
                    mask = 0.
                gap = rng.random()
                for step in range(4):
                    density = mask * min(1.,max(0.,(gap+.4*mask-.21*step)*5))
                    gray = round(255*(.65-.4*density))
                    px = bytes((gray,gray,gray,round(255*density))) * 2
                    offset = (32*shape+2*i)*4
                    for yoff in range(2):
                        rows[32*step+2*j+yoff][offset:offset+8] = px
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR",struct.pack(">2I5B",128,128,8,6,0,0,0))
            + chunk(b"IDAT",zlib.compress(b"".join(b"\0"+r for r in rows),9)) + chunk(b"IEND",b""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination",type=Path,help="New textures/fpp/smoke.png")
    args = parser.parse_args()
    with args.destination.open("xb") as out:
        out.write(atlas())
