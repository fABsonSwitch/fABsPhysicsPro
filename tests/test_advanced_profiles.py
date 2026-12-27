"""Validate local FFT profiles, their complete water programs and private cache reuse."""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from test_photon import expand
import export_fft as fft
import shader_cache as cache
import shader_profile as profiles


def check(source, jar, gpu):
    original = sha256(source.read_bytes()).digest()
    family = profiles.inspect_pack(source)["family"]
    clock = 7 if family.startswith("photon-") else 4
    settings = cache.Settings(mode="fft", origin=(608, -3552))
    assert settings.resolution == 256 and cache.Settings().resolution == 128
    assert cache.Settings(mode="fft", resolution=128).resolution == 128
    with TemporaryDirectory(dir=cache._cache_dir(cache.CACHE)) as tmp:
        root = Path(tmp)
        def build():
            return cache.prepare(source, settings, foam_jar=jar, cache_dir=root)
        result = build()
        assert result["status"] == "created", result
        assert build() == dict(result, status="hit")
        with ZipFile(result["path"]) as z:
            assert z.testzip() is None
            assert (fft.MATERIAL in z.namelist()) == bool(jar)
            if jar:
                assert sha256(z.read("shaders/texture/fpp-fft-foam.png")).hexdigest() == fft.FOAM_HASH
                props = z.read(fft.PROPS)
                assert props.count(b"customTexture.fppFftFoam = texture/fpp-fft-foam.png") == 1
                assert b"texture.gbuffers.fppFftFoam" not in props
                assert fft.foam_mips.BIND.encode() in props
                assert b"texture2DLod(fppFoamLevels" in z.read(fft.MATERIAL)
                transform = z.read(f"shaders/world0/deferred{clock+1}.csh")
                phase = transform.split(b"float phaseTime=",1)[1].split(b";",1)[0]
                assert phase.startswith(b"1.5*(")
                material = z.read(fft.MATERIAL).replace(b"texelFetch2D(", b"texelFetch(")
                assert b"float seconds="+phase+b";" in material
                assert z.read(fft.foam_mips.ENTRY)[16:24] == bytes.fromhex("0000040200000815")
            assert b"horizontal[" in z.read(f"shaders/world0/deferred{clock+3}.csh")
            for stage in ("vsh", "fsh"):
                (root / ("clock."+stage)).write_bytes(z.read(f"shaders/world0/deferred{clock}."+stage))
                source_text = expand(z, "shaders/world0/gbuffers_water."+stage)
                assert "fppSpectrum(" not in source_text
                assert "fppFftVertex(" in source_text and "fppFftNormal(" in source_text
                if stage == "fsh" and jar:
                    assert source_text.count("fppFftCoverage(") >= 2
                defines = "#define MC_VERSION 260400\n#define MC_HAND_DEPTH 0.125\n#define MC_SHADOW_QUALITY 1.0\n"
                if family.startswith("bliss-") and "#define varying " not in source_text:
                    # Match the legacy translation used by the standalone debris test.
                    # These aliases are never written to the shader ZIP.
                    source_text = source_text.replace("#version 120", "#version 430 compatibility", 1)
                    defines += "#define varying "+("in" if stage=="fsh" else "out")+"\n"
                    defines += "#define texelFetch2D texelFetch\n#define texture2DGradARB textureGrad\n"
                    print("WGL compatibility aliases for", family, stage)
                enriched = source_text.replace("\n", "\n"+defines, 1)
                (root / ("water."+stage)).write_text(enriched, encoding="utf-8")
            if gpu:
                subprocess.run([gpu.resolve(), root, "--water"], check=True)
    assert original == sha256(source.read_bytes()).digest()
    print(family, "FFT passed", "with foam" if jar else "without foam", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="+")
    parser.add_argument("--foam-jar", type=Path)
    parser.add_argument("--gpu", type=Path)
    args = parser.parse_args()
    for path in args.source:
        check(path, args.foam_jar, args.gpu)
