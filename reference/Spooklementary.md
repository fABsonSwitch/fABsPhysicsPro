# Spooklementary 2.0.4

Use a private copy of the exact 2.0.4 shader tree. Choose a new output name and an origin near the water.

```text
python -B tools/export_spooklementary.py Spooklementary_v2.0.4.zip private-spooky.zip --origin 608 -3552
python -B tools/export_spooklementary.py Spooklementary_v2.0.4.zip private-spooky-fft.zip --fft --origin 608 -3552 --resolution 256 --heading 122 --foam-jar v190b.jar
python -B tests/test_spooklementary.py Spooklementary_v2.0.4.zip --gpu build/water154.exe --fft-gpu build/fft-gpu.exe --jar v190b.jar
```

The supplied pack has an older material injection marker and no V3 calls. The two Overworld water entry points load a private program and two private material includes for the IPBR and custom routes. The originals remain available to other passes. Both options use native depth tags and material 32000.

## Classic

Classic uses the 2×1 deferred7 clock and the older pack integration's 1.4 vertical normal component.

Depth-tagged surface vertices skip the original vertex wave. Positive-depth vertices take one 13-band sample. Marked horizontal water fragments take one sample of 13–48 bands depending on `--detail`, default 48. This branch bypasses the pack's parallax, bump and generated normal paths and reuses the result for highlights. The original material still controls shoreline foam, color and reflections. These counts describe shader source paths. No frame timing was measured.

## Advanced

The `--fft` option selects four cascades and uses the clock in deferred4 followed by five compute dispatches in deferred5 through deferred7_b. The original optional custom image feature becomes required. Other pack features remain available. One FFT displacement per tagged positive-depth vertex moves XYZ. One filtered normal evaluation uses the interpolated original XZ coordinates and yields the crest history. The private foam option uses that history, native depth and the verified v190b texture to blend into the existing water color before lighting and reduce reflections. Omitting the JAR leaves the pack's own foam. No ripple field is added.

The three Classic and five advanced configurations linked on the local RTX 2080 Ti, including IPBR and two alternate resource-pack modes, with the supplied foam texture and explicit gradients in advanced tests. The GPU solver matched reference checks at 64, 128 and 256 cells per side and four times from 0 to 900 seconds. Maximum RMS errors were below 0.000205 for displacement and 0.000211 for packed normals and history. Tests checked ZIP preservation, rejection of changed and previously adapted inputs, and mutually exclusive wave branches. Live Arke resource binding, material mapping, depth transfer, foam brightness, reflections, shadows and shoreline behavior require visual checks.
