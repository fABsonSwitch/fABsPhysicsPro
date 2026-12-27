# ID 09 · Classic foam under Bliss

**Classic foam applies to the inspected Java Bliss setup.** The Fabric 26.4 profile has Iris enabled with Bliss 2.1.2, Physics Mod 3.2.8, `oceanRenderer=0`, foam amount 0.8 and opacity 0.5. `OceanWorld.isFftOceanEnabled` selects FFT only at 1. The existing log names Bliss at 23:55:30 and reports successful construction of both ocean programs at 23:55:36 and 23:55:54. Compiling both programs does not identify which one draws. The profile setting selects Classic. Scene brightness depends on the selected pack.

## Why the shader pack label is misleading

The supplied pack's Mod Support menu includes `PHYSICS_MOD_OCEAN_IS_NOT_SUPPORTED`. No matching switch was found in v190b. Bliss declares no custom Physics Ocean API. The Fabric `MixinProgramSet` fallback processes gbuffers_water with `ShaderInjectionOcean.getFragmentSource`. Bliss selects the generic OTHER path. The included waterBump routine matches its `getWaveNormal` branch.

This branch loads the legacy Classic ocean functions, changes the normal Y coefficient from 0.6 to 1.4, and computes wave shading at the configured detail. It blends both primary and secondary fragment outputs toward the interpolated vertex lightmap RGB with target alpha 1. Full RGBA matters here, since Bliss uses secondary alpha for material classification. Verify output attachments separately in 3LR. The FFT include and foam animation PNG use a different path.

## Inputs and integration

[foam.glsl](../shaders/foam.glsl) contains standalone fragment helpers. [Foam.h](../src/Foam.h) is a portable numerical reference. The Bliss 3LR exporter accepts an optional `--foam-jar` path for local testing. No third-party shader or texture is included in this repository. Keep the resulting ZIP private.

1. Supply an authorized 256 × 256 × 16, two-channel normalized 8-bit texture, with repeat addressing on all axes, linear filtering and explicit level zero. Java's `PhysicsMod` reads a 2,097,152-byte Classic volume. `PhysicsRenderUtil` expands RG8 for upload and `OceanRenderer` binds it with the repeat sampler. Both supplied loaders have matching volume hashes. Missing data should disable foam. Never substitute an unbound zero texture, which can still generate bright crests.
2. In the exporter’s fragment version of `fppSpectrum`, return the final drag-adjusted X/Z phase as an additional output. Divide the final internal position by `0.035 * FPP_HORIZONTAL` to recover anchor-relative blocks. Keep the original world X/Z minus the common wave anchor for the second coordinate input. The existing portable `classic::Surface` exposes `phaseX`, `phaseZ` and `pixelHeight`. Geometry-only height is insufficient.
3. In the generic Bliss path use 1.4 for normal Y before normalization, then apply ripple slope corrections. Supply the upward normal Y before distance normal flattening or front/back reversal. The existing exporter and portable Classic normal use 0.6. Recompute the Bliss normal from the slopes before evaluating coverage. Ripple height contributes through combined fragment height and normal. The extra ripple-foam intermediate in the legacy include never enters final coverage.
4. Call `fppClassicFoam` with the texture, original local X/Z, dragged X/Z, water weight, full pixel height, normal Y, unscaled elapsed simulation seconds, the two controls and distance blend. Java passes separate ocean and global clocks. Current colortex22 wave time includes weather and speed and cannot replace the global clock. The volume repeats every 360 global seconds. Use a distance blend of 1 when distant ocean fading is off.
5. In the actual water draw only, call `fppApplyClassicFoam` after both final color assignments. Pass lightmap RGB sampled per vertex and interpolated. Preserve other translucent materials. Verify the actual 3LR attachment layout and lightmap interpretation before enabling. The adapter uses an RG8 3D texture on the gbuffers pass.

## Controls and verification

Classic, ripple and FFT exporters accept `--foam-amount` and `--foam-opacity` alongside `--foam-jar`. Both sliders in v190b range from 0 to 2 in increments of 0.01. The defaults are 0.8 and 0.5. The FFT amount also sets the strength of new foam in the simulation. Re-export to change values.

The raw 256 × 256 × 16 Classic texture stretched into vertical bands beyond its first tile in Arke 0.1.9. The exporter now pads each face with the opposite edge and adjusts the repeat coordinates to sample the original extent. The private volume is 258 × 258 × 18. [Exporter checks](../tests/bliss-export.py) compare each padded row with the supplied texture, including corners and depth boundaries. Both loaders produced matching files.

On 27 December 2026 a private OpenGL 4.6 comparison on an RTX 2080 Ti evaluated the supplied Classic fragment calculation and the port at 262,144 combinations of coordinates, phase, normal, height and controls. The unpadded repeat comparison produced a peak error of 0.000001014. With clamped sampling and the padded volume the RMS difference was 0.00003184 and peak was 0.001673. Both returned average coverage 0.0177205 across the 16,384 default-control samples. These measure the shader calculation and exclude scene lighting.

In Bedrock at 3440 × 1440, dev.45 with the 46c diagnostic displayed the tiled red and green channels, interpolated light, coverage and ordinary water side by side. Vertical smearing cleared. Coverage was sparse at the shallow platform and formed moving patches farther offshore in a storm. The test does not establish identical final compositing between Java Bliss and 3LR.
