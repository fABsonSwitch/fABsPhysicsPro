"""Check exact single-channel mip rounding, wrap gutters and row mapping."""
import sys
from pathlib import Path
from zipfile import ZipFile
import zlib
from hashlib import sha256

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import export_fft as fft
import foam_mips as m


def verify(jar):
    with ZipFile(jar) as z:
        source = z.read(fft.FOAM)
    assert sha256(source).hexdigest() == fft.FOAM_HASH
    image = m.atlas(source)
    raw = zlib.decompress(b"".join(data for tag,data in m.chunks(image) if tag==b"IDAT"))
    assert len(raw)==2069*1027
    rows = [raw[i+1:i+1027] for i in range(0,len(raw),1027)]
    assert m.reduce_rows(bytes(range(0,8)),bytes(8))==bytes([0,1,2,3])
    assert m.reduce_rows(bytes([2,0,3,0,6,0,7,0]),bytes(8)) == bytes([0,1,1,2])
    previous = None
    for level in range(1,12):
        n = 2048 >> level
        y = 2048-2*n+2*(level-1)
        assert rows[y] == rows[y+n] and rows[y+n+1] == rows[y+1]
        body = [row[1:n+1] for row in rows[y+1:y+n+1]]
        for i,line in enumerate(body):
            row = rows[y+i+1]
            assert row[0]==line[-1] and row[n+1]==line[0] and not any(row[n+2:])
            if previous:
                for x,value in enumerate(line):
                    total = sum(sum(r[2*x:2*x+2]) for r in previous[2*i:2*i+2])
                    assert value == (total+1)//4
        previous = body
    assert y+n+2 == len(rows)
    assert previous == [bytes([144])]
    print("11 levels passed, terminal lookup",previous[0][0])


if __name__=="__main__":
    verify(sys.argv[1])
