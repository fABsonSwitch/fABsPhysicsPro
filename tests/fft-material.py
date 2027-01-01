"""Compare a released Advanced Water foam material with the current exporter.

Uses the same 256-cell Bliss pack for both runs. The synthetic plane covers
the viewport. Timings exclude Arke, terrain, reflections and the game.
"""
import argparse
from hashlib import sha256
from pathlib import Path
from statistics import median
import struct
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile
import zlib

from test_fft_export import fft, run_gpu


def pixels(data, w, h):
    records = iter(fft.foam_mips.chunks(data))
    assert next(records) == (b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0))
    raw = zlib.decompress(b''.join(data for tag, data in records if tag == b'IDAT'))
    assert len(raw) == (w + 1) * h
    prev = bytes(w)
    for i in range(0, len(raw), w + 1):
        row = bytearray(raw[i+1:i+w+1])
        fft.foam_mips.unfilter(row, prev, raw[i], 1)
        yield row
        prev = row


def compare(pack, exe, runs):
    with TemporaryDirectory() as tmp, ZipFile(pack) as z:
        root = Path(tmp)
        original = z.read(fft.MATERIAL).decode()
        current = fft.expand("foam.glsl", 256, 122, tunable=True)
        if original == current:
            raise ValueError("Expected a distinct baseline material")
        run_gpu(exe, root, z, 12, 256, 122)
        for name, width, height in [('fpp-fft-foam', 2048, 2048), ('fpp-foam-levels', 1026, 2069)]:
            data = z.read('shaders/texture/' + name + '.png')
            if width == 2048:
                assert sha256(data).hexdigest() == fft.FOAM_HASH
            (root / (name + '.r8')).write_bytes(b''.join(pixels(data, width, height)))
        fragment = root / 'water.fsh'
        source = fragment.read_text(encoding='utf-8')
        assert source.count(original) == 1
        assert 'fppFftN=256.0;' in source
        for near, far in [(2, 220), (1, 12), (30, 1200)]:
            (root / 'screen.vsh').write_text(f"""#version 430 compatibility
varying vec2 fppFftPoint;
void main() {{
    float depth=gl_Vertex.y<0.0?{near}.0:{far}.0;
    fppFftPoint=vec2(gl_Vertex.x*depth,depth);
    gl_Position=vec4(gl_Vertex.xy*depth,0.0,depth);
}}
""", encoding='utf-8')
            timings, expected = {}, {}
            for run in range(runs):
                for index in ([1, 0] if run % 2 else [0, 1]):
                    fragment.write_text(source.replace(original, current) if index else source, encoding='utf-8')
                    out = subprocess.check_output([str(exe.resolve()), tmp, '256', '122', '--timing'], text=True)
                    for line in out.splitlines():
                        if line.startswith('Material us '):
                            scene, _, micros = line.split()[2:5]
                            timings.setdefault(scene, [[], []])[index].append(float(micros))
                    for width, height in [(1718, 664), (1920, 1080), (3440, 1440)]:
                        raw = (root / f'{width}.rgba16f').read_bytes()
                        assert len(raw) == width * height * 8
                        fingerprint = sha256(raw).digest()
                        if expected.setdefault(width, fingerprint) != fingerprint:
                            raise AssertionError(f'Changed output at {width}, depth {near}..{far}, run {run} variant {index}')
            assert len(timings) == 3
            for scene, (before, after) in timings.items():
                print(f'{near}..{far} {scene} identical, median {median(before):.3f} -> {median(after):.3f} us')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('pack', type=Path)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--runs', type=int, default=3, choices=range(1, 21))
    compare(**vars(parser.parse_args()))
