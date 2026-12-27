# MakeUp Ultra Fast 9.6b

Use a private copy of the exact 9.6b shader tree. The exporter shares ZIP validation and clock setup with `export_spooklementary.py`.

```text
python -B tools/export_makeup.py MakeUp-UltraFast-9.6b.zip private-makeup.zip --origin 608 -3552
python -B tools/export_makeup.py MakeUp-UltraFast-9.6b.zip private-makeup-fft.zip --fft --origin 608 -3552 --resolution 256 --heading 122 --foam-jar v190b.jar
python -B tests/test_makeup.py MakeUp-UltraFast-9.6b.zip --gpu build/water154.exe --fft-gpu build/fft-gpu.exe --jar v190b.jar
```

MakeUp has no V3 ocean calls. Its Overworld wrappers now select private vertex and fragment programs. The generic water, hand and distant water entry points remain intact.

## Classic

The GLSL 120 programs sample the two centres of the deferred7 clock with explicit LOD zero. Native depth tags and MakeUp's water material 10008 gate a single 13-band displacement before TAA jitter. World, view, projected and fog positions use the same height.

Marked horizontal water shades once at 13–48 bands depending on `--detail`, default 48. The adapter projects the Classic normal into MakeUp's tangent basis for both stock angle-dependent reflection and refraction. Its original wave sampler is confined to fallback water with stock waves enabled. Glass skips both wave samplers. These are source-level branch counts, without frame timing measurements.

## Advanced

The `--fft` option uses [the shared FFT exporter](../tools/advanced_water.py). It requires custom images and raises only the two Overworld water wrappers to GLSL 130 for integer texture fetches and foam noise. The clock runs in deferred4 and the FFT uses deferred5 through deferred7_b. One four-cascade displacement moves XYZ before jitter. The original XZ coordinates drive a single filtered normal and crest history. Supplying the verified v190b JAR enables foam blending in the pack's local light before final fog and color processing. Omitting the JAR exports no foam texture. No ripple field is added.

Three Classic and five advanced configurations linked on the local RTX 2080 Ti, including vanilla water with locked shadows and disabled AA with refraction off. The GPU solver passed at 64, 128 and 256 cells per side and four times from 0 to 900 seconds. Displacement RMS stayed below 0.000205 and packed normal and history RMS below 0.000211. Tests verified the original ZIP, clock coordinates, program routing, explicit foam gradients and rejection of edited and already converted packs. Check actual Arke custom images, water ID, depth tags, TAA stability, foam brightness, glass, banks, reflections and underwater viewing before claiming live support.
