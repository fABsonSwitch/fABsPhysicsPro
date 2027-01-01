"""Opt in a completed Physics Pro FFT pack to Playback's render clock."""
import argparse
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

TAG = b"FPP-replay1"
CLOCK = """    // A replay sample includes its sub-tick. No wall time or daylight
    // advance may be added a second time during a slow video export.
    if(stamp.w==732.0 && (stamp.z==2.0 || stamp.z==3.0) && age>=0.0 && age<=1.0 &&
       stamp.x>=0.0 && stamp.x<524288.0) {
        bool resetHistory=t.y<1.0 || stamp.x<s.x || stamp.x-s.x>0.20;
        bool repeated=stamp.x==s.x;
        s=vec4(stamp.x,0.98+0.12*weather,1.45+0.35*(3.0+weather),619.0);
        t=vec4(float(now),resetHistory ? 2.0 : (repeated ? 3.0 : 1.0),0.0,stamp.z==2.0 ? -441.0 : 441.0);
        fppState=gl_FragCoord.x<1.0 ? s : t;
        return;
    }
    // Restore the compensated sum's residual before returning to live play.
    if(t.y>=1.0)t.y=0.0;
"""
OLD = "        float old=(frameCounter>0 && previous.a==913.0 && previous.y>=0.0 && previous.y<=1.0) ? previous.y : 0.0;"
FOAM = "        foam=clamp((old-0.001)*(0.90+0.099*0.9)+source,0.0,1.0);"


def replace(data, key, value):
    if data.count(key) != 1:
        raise ValueError("Unexpected shader anchor " + key[:55])
    return data.replace(key, value)


def patch_archive(source: Path, target: Path):
    with ZipFile(source) as z:
        prefix = z.comment.removeprefix(b'FPP-tris-v2').removeprefix(b'FPP-liquid')
        signature = b'fABsPhysicsPro/Bliss-fft-v1'
        if prefix[:-16-len(signature)] != b'FPP-layeredFPP-ripplesFPP-windFPP-syncFPP-holdFPP-tune1' or not prefix.endswith(signature):
            raise ValueError("Expected a complete tunable Physics Pro shader")
        if len(z.namelist()) != len(set(z.namelist())):
            raise ValueError("Duplicate archive paths")
        changes = {}
        counts = [0, 0, 0]
        for name in z.namelist():
            if not name.endswith(('.glsl', '.csh', '.fsh', '.vsh')):
                continue
            raw = z.read(name)
            if b'bool syncTag=tag.r==251.0' in raw:
                text = replace(raw.decode(), "tag.a==252.0 || tag.a==253.0", "tag.a>=252.0 && tag.a<=255.0")
                counts[0] += 1
            elif b'bool hold=stamp.w==732.0' in raw:
                anchor = '    bool prepaid=fract(t.x)>0.25;'
                text = replace(raw.decode(), anchor, CLOCK + anchor)
                text = replace(text, 'stamp.z>=0.0 && age>=0.0', 'stamp.z>=0.0 && stamp.z<2.0 && age>=0.0')
                counts[1] += 1
            elif b'previous.a==913.0' in raw:
                text = replace(raw.decode(), OLD, OLD + """
        float history=texelFetch(colortex22,ivec2(1,0),0).y;
        if(history==2.0)old=0.0;""")
                text = replace(text, FOAM, FOAM.replace('foam=clamp', 'foam=history==3.0 ? old : clamp'))
                counts[2] += 1
            else:
                continue
            changes[name] = text.encode()
        if not all(counts) or counts[1] != counts[2]:
            raise ValueError(f"Incomplete receiver, clock and foam passes {counts}")
        with ZipFile(target, 'x', compression=ZIP_DEFLATED) as out:
            out.comment = TAG + z.comment
            for name in z.namelist():
                out.writestr(name, changes[name] if name in changes else z.read(name))
        return counts


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    args = parser.parse_args()
    print(patch_archive(args.source, args.target))
