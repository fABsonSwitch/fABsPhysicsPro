"""Client fallback for liquid particles on unmodified terrain shaders."""
from pathlib import Path
import json
import math
import struct
import zlib


def rgba_png(width, height, data):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind+data))
    header = struct.pack(">IIBBBBB",width,height,8,6,0,0,0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR",header) + chunk(b"IDAT",zlib.compress(data,9)) + chunk(b"IEND",b"")


def drop():
    # Analytic normal and edge coverage for one camera-facing water droplet.
    data = bytearray()
    for y in range(32):
        data.append(0)
        for x in range(32):
            u, v = (x-15.5)/15.5, (y-15.5)/15.5
            d = math.hypot(u, v)
            z = math.sqrt(max(0., 1.-d*d))
            highlight = max(0., -.30*u-.45*v+.84*z)**36
            rim = (1.-z)**3
            opacity = max(0., min(1., (1.-d)*15.5)) * (.47+.38*rim)
            for base in (.13, .50, .76):
                data.append(round(255*min(1., base+.32*rim+.82*highlight)))
            data.append(round(255*opacity))
    return rgba_png(32,32,data)


def liquid_files():
    root = Path(__file__).resolve().parents[1] / "packs/PhysicsPro"
    name = "particles/liquid_drop.json"
    return {name:json.dumps(json.loads((root/name).read_text()), separators=(",",":")).encode(),
            "textures/particle/fpp_liquid_drop.png":drop()}
