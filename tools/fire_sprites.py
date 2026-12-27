"""Generate a looping fire atlas with original analytic masks and transparent gutters."""
import argparse
import math
import struct
import zlib
from pathlib import Path

SIZE = 32
W, H = 8 * SIZE, 9 * SIZE


def chunk(name, data):
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))


def unit(n):
    return min(max(n, 0.), 1.)


def texel(frame, x, y):
    if frame >= 64:
        if frame == 64:
            return 1., 1., 1., unit(1.-math.hypot(x, y))**.65
        if frame == 65:
            return 1., 1., 1., unit(1.-max(abs(x), abs(y))*1.25)**.35
        if frame == 66:
            return 1., 1., 1., unit(1.-math.hypot(x, y)*1.13)**1.4
        return 0., 0., 0., 0.
    t = math.tau*frame/64
    h = .5-.5*y
    # Counter-rotating harmonics give the tip a smooth wrap at frame 64.
    curl = h*(.24*math.sin(4*t-8*h)+.12*math.cos(7*t-14*h))
    mass = 0.
    for side in (-1, 0, 1):
        tip = .82+.09*math.cos(3*t+side*2.2)-.13*abs(side)
        q = (h-.065)/(tip-.065)
        if 0. < q < 1.:
            u = x-curl-side*(.32+.07*math.sin(6*t-9*h+side))
            radius = (.43 if side == 0 else .25)*math.sin(math.pi*q)**.52*(1.22-.86*q)
            d = unit(1.-abs(u)/radius)
            mass = max(mass, d*unit(7*q)*unit(6*(1-q))*(1.-.18*abs(side)))
    # A warm core and thin red edge can be tinted cyan in the soul-fire pass.
    return 1., .32+.68*mass, .12+.88*mass**2, unit(mass*1.5)


def atlas():
    rows = [bytearray(W*4) for _ in range(H)]
    for tile in range(67):
        for j in range(1, SIZE-1):
            for i in range(1, SIZE-1):
                x, y = (i-15.5)/14.5, (j-15.5)/14.5
                rgba = texel(tile, x, y)
                pos = ((tile%8)*SIZE+i)*4
                rows[(tile//8)*SIZE+j][pos:pos+4] = bytes(round(255*v) for v in rgba)
    raw = b"".join(b"\0"+row for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W,H,8,6,0,0,0)) +
            chunk(b"IDAT", zlib.compress(raw,9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    data = atlas()
    with args.destination.open("xb") as stream:
        stream.write(data)
