# Spooklementary 2.0.4

Use a private copy of the exact 2.0.4 shader tree. Choose a new output name and an origin near the water.

```text
python -B tools/export_spooklementary.py Spooklementary_v2.0.4.zip private-spooky.zip --origin 608 -3552
python -B tests/test_spooklementary.py Spooklementary_v2.0.4.zip --gpu build/water154.exe
```

The supplied pack has an older material injection marker and no V3 calls. The two Overworld water entry points load a private program and two private material includes for the IPBR and custom routes. The originals remain available to other passes. The adapter uses the Classic v2 native depth tags, material 32000, the 2×1 deferred7 clock and the older pack integration's 1.4 vertical normal component.

Depth-tagged surface vertices skip the original vertex wave. Positive-depth vertices take one 13-band sample. Marked horizontal water fragments take one sample of 13–48 bands depending on `--detail`, default 48. This branch bypasses the pack's parallax, bump and generated normal paths and reuses the result for highlights. The original material still controls shoreline foam, color and reflections. These counts describe shader source paths. No frame timing was measured.

The default IPBR configuration and two alternate resource-pack modes with water styles 1 and 2 linked on the local RTX 2080 Ti. Tests checked ZIP preservation, rejection of changed and previously adapted inputs, and the mutually exclusive wave branches. Live Arke material mapping, depth transfer, actual sky and submerged reflections, detached shadows and shoreline behavior require visual checks. No FFT, simulated foam or ripple field is added.
