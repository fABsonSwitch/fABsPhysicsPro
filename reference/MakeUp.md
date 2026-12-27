# MakeUp Ultra Fast 9.6b

Use a private copy of the exact 9.6b shader tree. The exporter shares ZIP validation and clock setup with `export_spooklementary.py`.

```text
python -B tools/export_makeup.py MakeUp-UltraFast-9.6b.zip private-makeup.zip --origin 608 -3552
python -B tests/test_makeup.py MakeUp-UltraFast-9.6b.zip --gpu build/water154.exe
```

MakeUp has no V3 ocean calls. Its Overworld wrappers now select private vertex and fragment programs. The generic water, hand and distant water entry points remain intact. The GLSL 120 programs sample the two centres of the deferred7 clock with explicit LOD zero. Native depth tags and MakeUp's water material 10008 gate a single 13-band displacement before TAA jitter. World, view, projected and fog positions use the same height.

Marked horizontal water shades once at 13–48 bands depending on `--detail`, default 48. The adapter projects the Classic normal into MakeUp's tangent basis for both stock angle-dependent reflection and refraction. Its original wave sampler is confined to fallback water with stock waves enabled. Glass skips both wave samplers. These are source-level branch counts, without frame timing measurements. No extra foam, FFT or ripple field is added.

The stock configuration, vanilla-water plus locked shadows, and disabled AA plus disabled refraction all linked on the local RTX 2080 Ti. Tests verified the original ZIP, clock coordinates, program routing and rejection of edited and already converted packs. Check actual Arke support for the GLSL 120 clock, water ID, depth tags, TAA stability, glass, banks, reflections and underwater viewing before claiming live support.
