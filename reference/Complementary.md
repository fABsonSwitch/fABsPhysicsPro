# Complementary Classic water

Use a local copy of Complementary Reimagined or Unbound r5.10.1. The adapter recognizes each edition by its shader tree digest, independent of ZIP name. The supplied versions differ in the style setting in `shaders/lib/common.glsl`. Both use water material 32000 and share their V3 calls.

```text
python -B tools/export_complementary.py original.zip private-waves.zip --origin 608 -3552 --detail 1
python -B tests/test_complementary.py reimagined.zip unbound.zip --gpu build/water154.exe
```

The destination must be new. Choose an origin near the water being viewed. Keep converted packs private. The ZIP comment holds `FPP-complementary`, two little-endian signed 32-bit origin coordinates and `fABsPhysicsPro/Bliss-depth-v2`.

## Reference and scope

Fabric v190b for 26.4 routes V3 Classic through `ShaderInjectionOcean` and the two `ocean_v3_api_*_legacy.glsl` includes. The V3 path uses the vertical normal component 0.6 from `ocean_legacy.glsl`. The 1.4 replacement in the older shader-specific patch route does not apply here. Both supplied packs read only the normal and additional foam from the fragment result.

The exporter redirects the two Overworld water entry points to a private copy of their shared program. It supplies the existing V3 calls with 13 geometry bands and 13–48 normal bands. The native terrain alpha carries 128 plus the clearance. Tagged surface vertices skip the pack's second vertex wave, including zero clearance. Non-water, sides and zero-depth samples skip the fragment spectrum. The V3 path uses geometric normals on unmarked water, so the original non-V3 small waves can look different. Complementary retains its own lighting, reflections, refraction and shoreline foam. Additional simulation foam is zero. No ripple field, distant-ocean fade, shadow adaptation or FFT is included.

The clock uses the two-texel colortex22 target in Overworld deferred7. No other dimension, stock program, material or texture is rewritten. The test checks original file hashes, both detector results, output identity and layout, invalid inputs, and expanded water and clock linkage with and without the Iris define. All four pairs of clock and water programs linked on the local RTX 2080 Ti. Linkage does not verify Arke rendering.

In Arke, confirm the water ID and native terrain depth reach the shader, waves advance under clear and rainy skies, a boat follows the surface, shallow banks remain anchored, and glass, vertical water and submerged views remain usable. Check both editions separately.
