# ID 10 · Arke FFT export

[tools/export_fft.py](../tools/export_fft.py) builds a private test ZIP against the original local Bliss 2.1.2 3LR pack. The Fabric 26.4 profile checked during implementation uses Classic, detail 1, height 1, horizontal scale 1, speed 1, foam amount 0.8, opacity 0.5, rain 0.75 and thunder 0.25. The new pack selects FFT explicitly. No installed pack or game settings are changed.

```text
python -B tools/export_fft.py ORIGINAL.zip OUTPUT.zip --origin X Z --heading 122 --wind --resolution 128 --ripple-size 512 --layer 62 --foam-jar USER.jar
```

The default side is 256. Use 64 or 128 for reduced load. The heading in degrees is the initial horizontal wind direction from +X toward +Z. The Java fallback is 122°. Omitting `--ripple-size` removes the marker bridge and ripple simulation. Omitting `--foam-jar` removes the final textured foam material. The optional local material uses only the matching 2048² foam PNG identified by SHA-256 in both supplied v190b JARs. Do not distribute exported ZIPs.

## Native handoff

ZIP comment bytes are an optional ASCII `FPP-ripples` prefix only when using ripples, then optional ASCII `FPP-wind`, followed by little-endian signed X and Z origins, float32 heading in [0,360), uint32 grid side and ASCII `fABsPhysicsPro/Bliss-fft-v1`. This distinguishes FFT from the Classic depth contract. Preserve the same origin and side on CPU and GPU.

Initialize [fft::Clock](../src/FftOcean.h) at normalized `worldTime * 0.0385` seconds with speed 1 and scale 2.5. Each clock step calls `advance(0.05, 0.75f*rain + 0.25f*thunder)` for the elapsed world ticks, wrapping at 24000 and treating a jump over 20 as one. The GPU clock uses compensated float addition and restores unmultiplied thunder. It extrapolates by speed × 0.77 × the frame fraction in seconds, capped at 0.05. GPU dispatches run per rendered frame. The CPU can sample at each tick using `Ocean::update(seconds,false)`. Use `contact` with inverse horizontal iteration for bodies. Displacement, speed and area remain 1. Initializing from world time is a synchronization choice for Arke.

## Pipeline

- The existing depth and hull paths remain active. Deferred4 stores the FFT clock. The subsequent three compute passes are deferred5–7 alone or deferred12–14 after the ripple grid.
- The horizontal pass rebuilds each mode analytically using the seeded stream, dispersion and directional spectrum documented in [FFT.md](FFT.md). It folds evolution and conjugation into a workgroup-local radix-2 transform. The vertical pass uses the same butterflies and computes signed XYZ displacement. The final pass derives wrapped normals, filtered layer 3 slopes and temporal foam. RGBA32F and RG32F intermediates feed padded RGBA16F atlases. Each patch repeats its opposite border to isolate adjacent layers.
- The vertex shader applies all three displacement components. The fragment shader keeps the original anchor-relative XZ for the spectrum and uses the shifted location for ripple normals. Optional foam uses the stochastic triangular texture blend and two drifting noise fields. The final color blend is an adaptation to Bliss. The normal and foam lookup uses manually reduced levels since dev.46. The private texture uses the pack sampler's filtering. The renderer relies on the existing terrain mesh unless a separate subdivision path is enabled.

## Offline evidence

The [offscreen C++ test](../tests/fft-gpu.cpp) builds with MSVC C++20 /O2 /W4 /WX /fp:strict /DNOMINMAX. Run [test_fft_export.py](../tests/test_fft_export.py) with the original Bliss ZIP, Fabric and Forge paths and `--gpu PATH_TO_EXE`. It checks all three archive sizes, marker selection, bindings, stale pack rejection, both private textures and preservation of the final pass.

The local OpenGL 4.6 RTX 2080 Ti executed all three compute stages at 64², 128² and 256² with headings 122°, 322.75° and 0°. The test compares every XYZ, normal and foam texel plus all padded seams at 0, 1.75, 43.25 and 900 seconds. Worst XYZ RMS was below 0.000205 blocks and peak below 0.00227. Normal/foam RMS stayed below 0.000211. The clock compiled and water helpers linked in a small compatibility shader. These checks do not exercise Arke's transpiler, whole Bliss shaders, draw ordering, real water, client contacts, frame rate or game clocks.

## Reduced levels in dev.46

Two more compute passes reduce the four fields into padded levels. The first reduces blocks independently and the second finishes the coarsest levels. The water lookup blends adjacent levels using screen derivatives. Across 12 offscreen comparisons the largest reduced-level error was 0.000815. In a 3440 × 1440 Arke run on Bliss 3LR at 128², a temporary diagnostic showed nonzero data in all 28 reduced layers. Fog limited the distance check. This run used a fixed wind heading.

## Local heading in dev.47

Use `--wind` with the ripple resource pack and a ripple grid. The client samples the first camera cell per dimension and encodes the same heading for contacts and a single-pixel shader signal. The signal uses 20 bits, sent every tick during startup and twice a second thereafter. Without the resource pack at startup both paths keep the exported heading. The shader falls back after 600 frames without a valid message. If all markers are culled for that long the client and renderer can disagree until the next update. Restart the game after changing exports.

In the live Arke test the client sampled 292.30054° and the diagnostic covered 292 pixels at one pixel per degree. The offscreen 128² check injected the same heading instead of the baked 122° and compared four times with the CPU reference. Peak position error was below 0.0022 blocks. The live Fabric profile remained on Classic. This is a renderer and numerical check, without a paired live Java FFT capture.
