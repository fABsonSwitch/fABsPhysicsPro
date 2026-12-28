# Liquid surfaces on Arke and Bliss 3LR

## Private export

Run `python -B tools/export_liquid.py existing-ocean.zip liquid.zip` on a generated Classic depth-v2 or FFT-v1 Bliss 3LR ocean pack. Apply any ripple and relay exports first. A new ZIP is mandatory. The exporter prefixes the original comment with `FPP-liquid` and retains the binary origin, spectrum and ripple metadata. The ZIP includes the supplied third-party shader pack and is for local testing only.

Use `python -B tools/export_liquid.py old.zip updated.zip --update` for either the original highlight-only stage or the tinted stage without refraction. This preserves the ocean, fog, smoothing and ZIP marker settings and updates only the matching liquid shader. Select the new ZIP in Arke. The exporter rejects edited or already updated liquid stages and unfamiliar transmission layouts.

The initial diagnostic uses the nearest particle surface. Add `--filter` to another fresh export for the two Java smoothing passes. The optional `--radius` should match the configured solver particle radius, default 0.075 blocks. It is independent of the 1.62 render multiplier. A single R32I image requires about 7.9 MiB at 1920 × 1080. Filtering adds a second one.

Stage [liquid_surface.json](../packs/PhysicsPro/particles/liquid_surface.json) with the client RP. Own one [liquid::ClientLiquidRender](../src/client/ClientLiquidRender.h). Call after the two simulation steps once per unpaused local level tick.

```cpp
auto draw = renderer.draw(player, simulation, enabled && overworld && liquidTag,
                          liquid::DrawOptions{1024, 32.f, solverRadius});
if (!draw.ready) {
    // Caller can choose a separate RP fallback for enabled liquid.
}
```

The default gate is closed. `ready` only confirms that the requested path has its effect registered and its input parameters are valid. `sent` counts SDK submissions. The stats also expose seen, invalid, distant, surface, interior, thinned and overBudget counts. Each effect lives 50 ms. There is no retained simulation span, per-level event subscription or global renderer state. Avoid duplicate fallback drawing when a frame has no particles.

## Reference and adaptation

Both supplied v190b archives have matching liquid mesh, classifier, core liquid vertex and fragment stages, Iris depth helpers and Gaussian stages. The non-Iris helper differs. The supplied sphere has 42 unit-length vertices. Java instantiates this mesh, mixes the two centers at the render fraction, resolves depth into a separate texture and derives a normal from the lower-depth-jump difference on each axis. Its generic shader injection writes depth, projected water atlas coordinates and packed light. v190b supplies packed light 240. The six-neighbor classifier submits surface instances first and admits interiors by a stable hash threshold divided by the ceiling of the arena size over 200,000.

- [LiquidSurface.h](../src/LiquidSurface.h) classifies visible centers in the solver's kernel-sized cells. The solver defaults to 3,072 droplets and accepts up to 20,000. The filter can retain all 20,000 for classification. The game sends up to 1,024 surface markers per tick within 32 blocks. At that scale the Java interior threshold keeps all interior samples when space permits. The CPU filter uses the visible world grid, live count and solver ID as surrogates for the Java hash arena and previous-position seed.
- On compact pours that exceed the draw budget, the renderer first selects one representative per exposed cell, preferring full-size droplets over shrinking ones. Stable cell ranks decide ties when there are more exposed cells than markers. Spare markers use particle identity. Wide sparse fields and single-cell bursts use midpoint sampling. This selection is a Bedrock transport adaptation. It leaves the solver and collision radii unchanged.
- Each billboard transports motion from the previous solver step to the current one over one Bedrock tick. An invalid history or displacement over 1.2 blocks snaps to the current sample. Quantization is 1/2,048 block. The one-tick interpolation cannot reproduce a separate 40 Hz render clock. The material and UV checks isolate this carrier from ordinary particles and ripple markers.
- The particle fragment stage computes a spherical front cap and takes the atomic maximum of positive reciprocal axial depth. It discards the marker color. The Overworld composite reads that image, checks scene and distant geometry depth, reconstructs a normal in view space and calls the private pack's existing water lighting, without ocean bump perturbation. Existing world, Nether and End shader sources are retained. This uses a camera-facing cap approximation and a fixed conventional water tint when vanilla-like shading is selected. It does not write scene depth or reproduce the Java atlas projection. Downstream depth-based effects may therefore differ.
- With filtering enabled the two composite compute stages use the v190b projected radius rounded and clamped to 2–64 pixels, depth sigma `max(3.2 * particleSize, 0.025)`, spatial sigma `max(radius / 3, 1)`, and eight-pixel hole search with the two-sided span and depth gates. Reciprocal depth is affine in perspective depth. Both images are requested cleared each frame. Terrain rejection happens in the final resolve, so a sample behind a solid can influence the smoothing near a silhouette. The passes require Arke to honor screen-relative images, compute scheduling and barriers before composite. If either compute dispatch is absent the original field is still available.

## Verification

### Refraction on Bliss 3LR

The v190b Iris helper reconstructs a world normal from the filtered liquid depth and supplies projected water UVs. ShaderInjectionLiquids passes the result to the selected pack's shading. The stream's distortion is therefore pack-specific. The 3LR terrain pass already stores water slopes, linear tint and original alpha in colortex11. Both horizon branches of the Overworld composite5 pass read that packed RGBA16 texture and use the alpha at the displaced coordinate to limit refraction. The horizon water composite previously wrote only color and material, leaving the underlying terrain's transmission in place.

The private Overworld liquid pass now copies the existing colortex11 texel before any early return. With Refraction enabled, only a depth-tested liquid sample with positive shaded coverage replaces it. The packed slope uses 0.5 + world normal XZ / 6, followed by the shaded linear tint and the input coverage before reflection. The downstream pack still controls how far light bends. No other water or fog source is replaced. This preserves foreground pixels at the current coordinate. Downstream sampling across adjacent translucencies, sky depth and glass still follows Bliss, since the stream does not replace scene depth.

The private ZIP checks accepted all 17 earlier local exports and compared the original and tinted migration cases, including actual copies of 53sky and dev.146. The only changed entry was the liquid water stage. Offscreen Classic, FFT and layered FFT tests used both particle carriers with horizon on and off. Each run covered 561 synthetic liquid pixels and reported a minimum added coverage of 0.51. The instrumented shader also checked packed transmission bytes and exact passthrough on foreground and empty pixels. The test harness exposes two color outputs, so the second run captures the third value inside the shader and signals a discrepancy through the first output. Actual Arke target rotation, a glass foreground and visible distortion over patterned terrain and the horizon still require a client check.

In dev.37 a reduced draw budget samples the full eligible stream within each priority class using deterministic midpoint spacing. With 3,072 exposed instances and a 1,024 draw budget it takes indices 1, 4, 7 through 3,070. A 437-draw test covers the same population with seven- and eight-entry intervals.

- MSVC C++20 `/O2 /fp:strict /W4 /WX` passed [liquid-surface.cpp](../tests/liquid-surface.cpp). The checks cover the classifier, six-neighbor priority, malformed centers and histories, range, cap, radius, empty frames and an actual 64-particle solver batch. The complete SDK draw call compiled in an isolated clang-cl object against LeviLamina 26.60.14.
- Build [liquid-gpu.cpp](../tests/liquid-gpu.cpp) with the same flags and `/EHsc /DNOMINMAX`. Run `python -B tests/test_liquid_render.py existing-ocean.zip --gpu path/to/liquid-gpu.exe --full`. The check generates temporary private ZIPs and expands shader includes in a temporary build directory. On RTX 2080 Ti the three expanded Overworld programs linked for Classic, FFT ripple and layered FFT. Offscreen GLSL passed 4,096 cap depth samples, overlapping-particle order, ordinary particle rejection, foreground occlusion and normal direction. The two smoothing passes matched a separate double-precision calculation over 4,096 samples with peak absolute reciprocal-depth error below 0.000008.

The full GPU test also renders the third output into an RGBA16 attachment. It runs the supplied pack's distortion function against those stored values and counts displaced texture samples on a 64 × 64 grid. The test checks that nearer terrain and all pixels outside the liquid footprint retain their original coordinates. This exercises transmission at a fixed distance and scale. It does not measure the final image after Arke post-processing.

## Filter timing

The two smoothing passes share a 16 by 144 sample tile within each workgroup. The 64-sample padding on both ends covers the maximum filter radius, including screen edges. Empty groups skip the tile load. Each active group uses 9 KiB of shared memory for samples. Regenerate the private shader library to use this change.

Extract the two filtered Overworld programs `composite.csh` and `composite_a.csh` into a private test directory as `vertical.csh` and `horizontal.csh`. Run `liquid-gpu.exe DIRECTORY --filter-bench`. The benchmark uses a separate final image so every pair of passes reads identical input. It measures 15 batches of eight passes per direction after 12 warm-up pairs and saves three 1920 × 1080 depth fields. Compare the binary files between builds, including the partial workgroups at the bottom of the image.

## In-game observations

The Windows client ran in a 3440×1440 test world with Arke 0.1.9 and a local layered 128 FFT Bliss 3LR export. A stick aimed at the west face of a stone block started the stream above the ocean. Dev.37 rendered individual reflective caps. Dev.39 with `--filter` produced softer reflections in the same view. The filtered stream was faint in front of bright water. Real-time shader switching and other shaders remain unverified.

Dev.39 recorded one opening and one closing, 87,592 particles generated, 87,592 contacts and no early retirement. The solver averaged 4.78 ms per active tick, including contact and audio work. Marker submission averaged 3.27 ms over 861 active ticks on this system. These exclude GPU cost. Two clicks reached the input listener. Some short test presses appeared to be missed before this point. The 114 cue submissions do not verify audible playback.
