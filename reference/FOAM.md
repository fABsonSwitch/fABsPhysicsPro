# ID 09 · Classic foam under Bliss

**Classic foam applies to the inspected Java Bliss setup.** The Fabric 26.4 profile has Iris enabled with Bliss 2.1.2, Physics Mod 3.2.8, `oceanRenderer=0`, foam amount 0.8 and opacity 0.5. `OceanWorld.isFftOceanEnabled` selects FFT only at 1. The existing log names Bliss at 23:55:30 and reports successful construction of both ocean programs at 23:55:36 and 23:55:54. Compiling both programs does not identify which one draws. The profile setting selects Classic. The visible intensity has not been measured.

## Why the shader pack label is misleading

The supplied pack's Mod Support menu includes `PHYSICS_MOD_OCEAN_IS_NOT_SUPPORTED`. No matching switch was found in v190b. Bliss declares no custom Physics Ocean API. The Fabric `MixinProgramSet` fallback processes gbuffers_water with `ShaderInjectionOcean.getFragmentSource`. Bliss selects the generic OTHER path. The included waterBump routine matches its `getWaveNormal` branch.

This branch loads the legacy Classic ocean functions, changes the normal Y coefficient from 0.6 to 1.4, and computes wave shading at the configured detail. It blends both primary and secondary fragment outputs toward the interpolated vertex lightmap RGB with target alpha 1. Full RGBA matters here, since Bliss uses secondary alpha for material classification. Verify output attachments separately in 3LR. The FFT include and foam animation PNG use a different path.

## Inputs and integration

[foam.glsl](../shaders/foam.glsl) contains standalone fragment helpers. [Foam.h](../src/Foam.h) is a portable numerical reference. Neither is wired into the exporter. No third-party shader or texture is included.

1. Supply an authorized 256 × 256 × 16, two-channel normalized 8-bit texture, with repeat addressing on all axes, linear filtering and explicit level zero. Java's `PhysicsMod` reads a 2,097,152-byte Classic volume. `PhysicsRenderUtil` expands RG8 for upload and `OceanRenderer` binds it with the repeat sampler. Both supplied loaders have matching volume hashes. Missing data should disable foam. Never substitute an unbound zero texture, which can still generate bright crests.
2. In the exporter’s fragment version of `fppSpectrum`, return the final drag-adjusted X/Z phase as an additional output. Divide the final internal position by `0.035 * FPP_HORIZONTAL` to recover anchor-relative blocks. Keep the original world X/Z minus the common wave anchor for the second coordinate input. The existing portable `classic::Surface` exposes `phaseX`, `phaseZ` and `pixelHeight`. Geometry-only height is insufficient.
3. In the generic Bliss path use 1.4 for normal Y before normalization, then apply ripple slope corrections. Supply the upward normal Y before distance normal flattening or front/back reversal. The existing exporter and portable Classic normal use 0.6. Recompute the Bliss normal from the slopes before evaluating coverage. Ripple height contributes through combined fragment height and normal. The extra ripple-foam intermediate in the legacy include never enters final coverage.
4. Call `fppClassicFoam` with the texture, original local X/Z, dragged X/Z, water weight, full pixel height, normal Y, unscaled elapsed simulation seconds, the two controls and distance blend. Java passes separate ocean and global clocks. Current colortex22 wave time includes weather and speed and cannot replace the global clock. The volume repeats every 360 global seconds. Use a distance blend of 1 when distant ocean fading is off.
5. In the actual water draw only, call `fppApplyClassicFoam` after both final color assignments. Pass lightmap RGB sampled per vertex and interpolated. Preserve other translucent materials. Verify the actual 3LR attachment layout and lightmap interpretation before enabling. This code assumes a legal sampler3D binding. The current pack adapter has no such binding.

## Verification

[Standalone tests](../tests/foam.cpp) passed clang-cl C++20 /O2 /W4 /WX /fp:strict. Synthetic data verifies RG channel order, three-axis repeat and linear interpolation, the UV drift floor, crest and pattern coverage, opacity, post-clamp distance fade, periodic time and a missing volume. The new GLSL has not been compiled or observed in game. Confirm in an isolated comparison with the same weather and camera, amount and opacity individually zero, both controls at profile defaults, and above- and below-surface views.
