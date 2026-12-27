# ID 08 · Ocean ripple simulation

[The portable kernel](../src/RippleKernel.h) models one water layer. The v190b Fabric and Forge 26.4 archives contain byte-identical `OceanRippleImpulse`, `OceanRippleRenderer`, its simulation and vertex writer classes, the four ripple shader stages, and classic, Iris and FFT ocean includes. The game simulates a height field. An impulse has no independent sprite animation or age.

## Surface API input

Read a caller-owned `FppSurfaceFrameV1` using [SurfaceApi.h](../include/SurfaceApi.h). Reuse that snapshot for every render frame until the sequence advances. Each `ripple::Grid` consumes the sequence once and continues simulation between ticks. The API holds 512 impulses and no backlog. Reset on world or layer changes, disabled effects or lost surface data. Use elapsed simulation seconds from the unscaled global clock.

`Grid::advance(seconds, {eyeX,eyeY,eyeZ}, frame, accepts)` takes a predicate for assigning the impulse to its layer. Java picks the first matching layer in iteration order. Test the original water column, including signed depth or clear height, and absolute Y distance from layer Y ≤ 2 + half ocean height. The existing `waterline::contains` takes full height, so supply ocean height + 4 and check the original ocean mask. Simulate up to three active layers nearest camera Y by distance to layer Y + 0.8888888. Release unselected slots.

The current WeatherScene supplies the correct signed strength, radius, mode, softness and width for ordinary movement, boat movement, entry and rain. Preserve that sign. Java uses feet plus smoothed displacement for entry. Movement emits at the current point and midpoint. Rain checks source water and the configured probability. Its integer argument 20 is unused. Java additionally emits radial impulses of strength −1 from qualifying water-contact rigid bodies and water explosions. Radius is twice the bounding-sphere radius or twice explosion strength respectively, with a 0.35 minimum. These extra producers are absent from the inspected surface stream.

## Shader integration

- Java uses a 64 × 64 block camera-centered field at 2048². Rasterize the impulses additively into a cleared R16_FLOAT target. Each disc combines a central Gaussian and a subtractive ring. Rain and boat modes taper at the edge. Boats gain another 15%. `profile` uses an explicit square for the signed ring distance and a reversed cubic taper to avoid shader-dependent negative-base power and inverted smoothstep behavior.
- Use two RG16_FLOAT history targets with linear clamp sampling and explicit zero outside the field. Reproject by the horizontal center delta over 64. Read current and previous heights, a four-neighbor Laplacian and the first-step impulse. Damping is 0.991, injection gain 1.35, propagation capped at 0.48 and the border damping width 0.045 in UV. Swap targets after the pass.
- Accumulate 1/60-second steps with at most five per render. New impulses force one step if none is due and reset the active budget to 480 steps before decrementing. Motion without an elapsed step only reprojects and fades the border. The field expires approximately eight simulation seconds after the last injection.
- `Grid::sample(x,z,baseNormal,factor,distantBlend)` returns **additional** vertex Y displacement and the **combined** surface normal. Classic shaders apply a 0.035 UV edge fade and multiply red by 0.01 and distant blend. Use the central slope from four neighbors, 0.042 strength and a maximum blend of 0.32. Negative wave factors suppress both effects. FFT samples at the horizontally displaced X/Z location without the classic sample fade or distant blend. Leave the ordinary camera, picking and entity heave on the base wave path.

## Verification and limits

[Portable checks](../tests/ripple-kernel.cpp) passed under clang-cl C++20 /W4 /WX /O2 /fp:strict for shapes, signed heights, normals, two-step propagation, overlapping impulses, sequence consumption, layer filtering, reprojection and expiry. A fixed-camera CPU run took 96.86 ms for 122 steps at 256² and 51.22 ms for two steps at 2048². The reference grid uses 32-bit floats and about 80 MiB at full resolution. Half-float writes, raster coverage and GPU filtering can change the reference values. A smaller grid also changes propagation and detail.

The full-size CPU implementation is too slow here for a 60 Hz render loop. A practical shader route needs per-layer history and a way to supply dynamic impulse data. No renderer binding, game hook, assets or live visual verification are included.
