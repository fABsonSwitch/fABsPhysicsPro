"""Bake the v190b linear foam lookup pyramid into a private wrapped atlas."""
from functools import lru_cache
import struct
import zlib

from export_item_masks import chunks, unfilter

ENTRY = "shaders/texture/fpp-foam-levels.png"
BIND = "customTexture.fppFoamLevels = texture/fpp-foam-levels.png\n"


def reduce_rows(top, bottom):
    # Round half-way samples down. Repeated upward ties brighten distant
    # levels compared with the R8 hardware mip chain on the reference GPU.
    return bytes((a+b+c+d+1)//4 for a,b,c,d in zip(top[::2],top[1::2],bottom[::2],bottom[1::2]))


def chunk(tag, data):
    return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))


@lru_cache(maxsize=1)
def atlas(verified):
    # Call only after comparing the source against the known v190b digest.
    records = iter(chunks(verified))
    header = struct.pack(">IIBBBBB",2048,2048,8,0,0,0,0)
    if next(records) != (b"IHDR",header):
        raise ValueError("Unexpected foam lookup format")
    raw = zlib.decompress(b"".join(data for tag,data in records if tag==b"IDAT"))
    if len(raw) != 2049*2048:
        raise ValueError("Unexpected foam lookup length")
    prev = bytes(2048)
    rows = []
    for i in range(0,len(raw),2049):
        row = bytearray(raw[i+1:i+2049])
        unfilter(row,prev,raw[i],1)
        rows.append(row)
        prev = row
    result = bytearray()
    while len(rows)>1:
        rows = [reduce_rows(a,b) for a,b in zip(rows[::2],rows[1::2])]
        for row in [rows[-1],*rows,rows[0]]:
            # A periodic one-texel border keeps bilinear taps inside each level.
            result += b"\0"+row[-1:]+row+row[:1]+bytes(1024-len(row))
    header = struct.pack(">IIBBBBB",1026,2069,8,0,0,0,0)
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",header)+
            chunk(b"IDAT",zlib.compress(result,3))+chunk(b"IEND",b""))
