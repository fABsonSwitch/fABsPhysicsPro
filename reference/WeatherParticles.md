# Native precipitation batch

The r50 experiment uses the existing modern particle callback. [WeatherParticles.h](../src/client/WeatherParticles.h) does not install a hook. The adapter draws the current CPU simulation and leaves stock weather suppression and fallback policy to the caller.

## Source measurements

Both supplied v190b archives use a 0.23 rain quad, 0.14 snow or dust quad and 16×16 textures. Rain faces along local −X with a stable random twist. When its normal points away from the observer the source flips X and Z. Snow and dust face the camera. WeatherParticle.calculateLight reads the prior cell. Motion and alpha are supplied by the current scene.

For rain, the five source streaks span 15, 7, 5, 9 and 10 texels. Mean alpha coverage across those spans is approximately 0.737, 0.226, 0.316, 0.243 and 0.606. The birth alpha at the default rain opacity is 175–214 out of 255. Average coverage therefore ranges from about 0.155 to 0.619 on the old solid RP quads. The half-thickness there is 0.014375 blocks and the half-length is 0.072–0.216. At 10 blocks a 0.02875-block streak is only around three vertical pixels on a 1440-pixel image with a 70-degree vertical field of view, before rotation or filtering. The old RP multiplies its alpha by coverage and leaves environment lighting to the engine. Thin streaks, low-coverage variants, dark blue albedo and a low local population can all contribute to low visibility.

[weather_atlas.py](../tools/weather_atlas.py) generates an original 256×128 RGBA atlas with ten padded 32×32 tiles. The procedural rain streaks preserve the measured integrated coverages with a soft edge and a lengthwise gradient. Snow uses small radial flakes and dust uses a sand-colored dot. There are no Java texture bytes in this artwork. The [effects exporter](../tools/export_effects.py) includes the atlas in local and ordinary packages. The resource name is `textures/fpp/precipitation`. No separate emitter is needed.

## Client integration

1. Tick thread calls `weather_particles::publish(player, {}, {})` to check the texture handle, load state and local model definition. Failure clears any old view. Use the RP fallback for that tick.
2. Pass matching spans of `FppPrecipitationV1` and stable 32-bit birth seeds to `publish` after simulation. The client-only batch accepts at most 9492 rows separately from the 512-particle public ABI. The adapter copies values into a new immutable frame. It never retains input spans. Missing seeds use color and kind as a stable but less varied fallback.
3. The existing render callback tests `levelKey()` against the visible level. After the original callback, and outside the existing recursion guard, call `render(screen,target,cameraPos,partial,level)`. The adapter verifies the subclient and identity world matrix. Rain uses EmitterTransformXY and the existing Java rotation helper. Snow and dust use RotateXYZ. Batches are limited to 4096 each, use particles_blend and share the existing debris recursion guard. There is no replacement of incoming engine data.
4. The shader and Bedrock receive scene alpha directly. Coverage is already encoded in the texture. BlockSource brightness and sky and block light are sampled on the tick thread with repeated cell and chunk lookups cached during publication. No world queries occur during rendering.
5. [WeatherView.h](../src/WeatherView.h) skips quads whose bounding sphere lies outside a side of the view, using the view and projection matrices on the screen context at that draw. It keeps every quad when those matrices cannot be interpreted. Rows keep their order and source batch. `hidden` counts skipped quads and `unculled` counts draws without a usable view.
6. Call `clear()` on world change or disable. The diagnostics report published frames, counts, submitted batches, sampled cells, unavailable assets and rejected inputs.

## Checks

- [Portable test](../tests/weather-particle-batch.cpp) passed MSVC C++20 /W4 /WX /O2 /fp:strict. It checks large camera coordinates, both normal directions, interpolation against precipitationPose, deterministic orientation and texture variants, malformed data and capacity. At 9492 drops, 100 iterations averaged 0.599 ms for preparation and 0.037 ms for interpolation on the local machine. These times use a constant light lookup and exclude graphics submission, live block queries and shader costs.
- [Pack test](../tests/test_weather_atlas.py) validated the PNG, padding, all ten sprites, integrated rain coverage, both ordinary signal settings and private variants using each supplied loader. The standalone header and a complete invocation passed a pinned 26.60.14 SDK syntax check.
- In a client test, compare rain against a bright and a dark background, normal movement and rapid camera turns, snow and desert dust. Check `missing`, `pending`, `noModel`, `unavailable` and `errors`. Verify terrain clipping and disappearance on a world switch independently from submission counters. Compare actual lighting and frame time under stock and Bliss before enabling the path for normal play.

## Live observations

r50, 3440 × 1440, Arke and the local Bliss 3LR adapter with the 0.1.50 effects pack. Rain changed angle in storms, cleared beneath a 13 × 13 roof and resumed on removal. Snow fell near the boundary between a frozen river and snowy plains at two altitudes. A second roof stopped flakes around the camera. Dust crossed the desert during rain and thunder and disappeared when clear. Looking up during precipitation exposed a rounded discontinuity in the clouds at an angle of about 55 degrees. This remains unresolved.

Across 7,831 active ticks the simulation and preparation averaged 1,546 µs and peaked at 13,678 µs. The peak population was 9,492. The rendering hook reported 12,305 calls and 26,053 batches. There was one pending texture lookup and no rejected draws. These counters exclude GPU time. Surface API v1 continues to expose at most 512 particles, evenly sampled across the live list.
