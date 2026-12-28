# Advanced water checks for v1.0.0

Use the client and a shader archive from the same release. Leave the shader ZIP intact in `mods/arke/shaderpacks/`. Enable Ocean Physics and select the ZIP in Arke. The eight release archives already contain the Advanced water programs.

## How to check a flat ocean

1. Confirm that the log shows `Enabling fABsPhysicsPro v1.0.0` and `FFT water enabled for the selected Arke pack` followed by the selected filename. A skipped or disabled pack cannot drive Advanced water.
2. Check a deep ocean in daylight. Stand still beside a fixed marker at the surface. Use nonzero wave height and speed. Compare the height of passing crests against the marker. Fine ripples alone do not establish that the surface is displaced.
3. Switch packs using Shader Settings. Wait for terrain to refresh, then check the filename and surface again. Repeat with daylight locked.
4. In rain, compare the water and nearby fire against distant terrain. Set **Ocean → Rain splash limit** to 0 to isolate other rain effects, then return it to 10. That limit applies to Physics Pro water impacts. Packs can draw their own rain streaks.

If the water stays flat, include the selected ZIP name, client version, graphics card, Arke and 3LR versions and the relevant startup and water lines when reporting the problem.

## Test coverage

The Windows test used LeviLamina 26.60.14, Arke 0.1.9, LLLayerRidge 0.1.3-beta.1 and an RTX 2080 Ti. The ocean scene used the Overworld with the sun fixed at noon. A second check disabled displacement on Bliss while retaining surface shading.

The native selection test in `tests/ocean-selection.cpp` takes a new scratch directory and a folder containing the eight release shader ZIPs. It exercises fresh installs, selection changes, missing or invalid packs, recovery and disabling shaders.

Run `python tests/test_fft_fallback.py <packs> --gpu <fft-gpu.exe>` with the harness built from `tests/fft-gpu.cpp`. It checks the wave clock and compares the FFT surface, normals and foam against CPU results. Vertex capture compares the deep-water response with a shallow control. This runs separately from the in-game Arke renderer.

These checks cover the selected packs in one Overworld scene. Other hardware, graphics presets, dimensions, boat interiors and multiplayer still need separate testing.
