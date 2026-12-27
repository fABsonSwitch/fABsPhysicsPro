# ID 10 · FFT ocean

[FftOcean.h](../src/FftOcean.h) is a portable, single-owner numerical reference. The supplied 26.4 Fabric and Forge v190b archives have matching SHA-256 for FftOceanSettings, OceanComputeParameters, OceanSimulation, FftOceanRenderer, FftOceanCpuSampler and the four compute stages. No shader source or game assets are included. The inspected Fabric profile selects Classic with `oceanRenderer=0`. FFT requires 1. Compiling the Java FFT program does not demonstrate a rendered FFT scene.

## Simulation inputs

Use `physics_pro::fft::Settings::controls(detail, heightMultiplier, horizontalScale, foamAmount)`. The usual detail thresholds are below 0.34 for 64, below 0.67 for 128, and otherwise 256 cells per side. Settings sanitation also accepts 32. Area clamps to [0.1,2] and displacement to [0,2]. Default settings include turbulence 0.096, foam strength 0.35 (amount × 0.4375, capped at 0.875), lifetime multiplier 0.9 and time scale 1.

| Cascade | Patch length | Visible distance | Vertical multiplier | Turbulence floor |
| --- | ---: | ---: | ---: | ---: |
| 0 | 5 | 40 | 0.5 | 0.5 |
| 1 | 20 | 160 | 0.5 | 0.25 |
| 2 | 100 | 800 | 0.6 | 0 |
| 3 | 600 | 1000 | 0.9 | 0 |

1. Sample the camera block's weather-domain horizontal wind heading once when FFT first activates in a world. The existing wind helper uses degrees from +X toward +Z, matching `atan2(z,x)`. Call `settings.heading(degrees)` before constructing `fft::Ocean`. The initialization fallback is 122°. Java reinitializes the spectrum for a revision, a speed difference ≥ 0.01 or wrapped angular change ≥ 3°. The present settings path always supplies 7.3 × 1.45 for spectrum wind. A live wind change does not by itself resample that first heading.
2. Keep a separate `fft::Clock`. Advance by unscaled simulation seconds with the same nonnegative clear + rain × rain setting + thunder × thunder setting used by Classic. The initial amplitude numerator is 2.5, speed 1. Both ease at rate 4 with elapsed time capped at 0.25 for easing. Amplitude targets 1.45 + 0.35 × (3 + weather), then divides by 1.45. Time speed targets 0.98 + 0.12 × weather. The clock integrates with a further 0.77 × nonnegative base speed. `Ocean::update(float(clock.seconds))` already applies the compute phase multiplier 1.5.
3. Update once per simulated render frame. The spectrum uses deep-water dispersion, a Pierson–Moskowitz energy distribution and directional spreading in the wind-rotated frame. Each bin has one seeded stream shared across cascade indices. Its two directions have independent Gaussian amplitudes and phases. The unrotated wave vector drives XYZ displacement. The two-axis transform conjugates once, takes the real part with alternating sign, and applies the cascade height scale only to Y. No normalization by grid area occurs.

## Renderer and contact paths

- `positions(layer)` exposes row-major signed XYZ displacements. `normalAndFoam(layer)` exposes encoded X normal, persistent foam and encoded Z normal. For texture upload, provide alpha 1. Normal generation uses wrapped centered differences, with a half-texel cubic B-spline for the last cascade. Jacobian folding feeds foam on layers 1–3. Layer 1 attenuates by a quarter. History advances per update. Read-only spans belong to the simulation. Never sample them concurrently with updates.
- Use positions relative to the wave anchor. `vertex(x,z,weight,clock.amplitude(),horizontalCameraDistance)` samples all four grids with periodic bilinear interpolation and cubic distance fade. Add the full XYZ displacement. Apply any [ripple height](RIPPLE.md) at the displaced horizontal location for a nonnegative weight, then distant blending. `cullingPadding` supplies the FFT renderer's additional bounds margin. Geometry and CPU sampling use separate paths.
- Java draws from array textures. Its fragment path generates mipmaps for normal/foam, samples layers 0 and 3 bicubically, decodes normal XZ, and adds cascade fades with biases 0.15, 0.20, 0.25, 0.25. It applies a 10% normal floor at zero weight, with negative weight disabling normal displacement. The combined foam signal still needs the FFT fragment material. Classic's RG volume is separate. FFT foam defaults include contrast 2.25, texture scale 1 and opacity 0.5.
- Java enqueues displacement readbacks at most every 50 ms and selects a completed matching revision. Until one exists, `fft::fallback` implements the 12-mode approximation. `contact(x,z,weight,clock.amplitude())` uses five inverse horizontal iterations and a final periodic interpolation, without camera-distance fades. Its patch length has a one-block minimum. Apply the existing layer range, clear-column texture and vertical warp in the caller. Keep the wave API v1 Classic contract intact.
- The CPU reference retains float grids. Java uses half-float spectrum/displacement/history textures with backend-dependent intermediates, so bit-exact GPU agreement is unverified. Reuse a simulation, run expensive work off the render and tick threads, and publish complete immutable snapshots. No runtime bindings, worker scheduling, GPU upload or final FFT foam material are implemented here.

## Standalone checks

[fft-ocean.cpp](../tests/fft-ocean.cpp) passed clang-cl C++20 /O2 /W4 /WX /fp:precise. Independent double-precision direct Fourier sums matched selected XYZ texels within 0.00001 across four cascades, multiple times, headings and sizes. Other checks cover settings, weather, fallback, zero mean, periodicity, horizontal contact inversion, foam history, culling and distance fade.

Latest local timings use one CPU thread, five successive updates and 1,000 contact queries. Each update includes all four grids, normals and foam. No GPU or game work is timed.

| Side | Initialize | Mean update | 1,000 contacts |
| ---: | ---: | ---: | ---: |
| 64 | 1.64 ms | 0.58 ms | 0.37 ms |
| 128 | 6.71 ms | 3.10 ms | 0.39 ms |
| 256 | 27.45 ms | 14.05 ms | 0.46 ms |
