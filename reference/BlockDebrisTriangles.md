# Private 3LR triangle prototype

This is an opt-in extension for the dev.50 client. It targets the Overworld textured and textured-lit particle pairs in generated Physics Pro 3LR packs. Existing shaders and untagged client frames continue to use regular particle rectangles.

## Geometry

[BlockDebrisTriangles.h](../src/BlockDebrisTriangles.h) uses the interpolated vertex transform from the direct mesh path. It splits each source triangle at the perpendicular from the opposite vertex to the longest edge. Each half fits an oriented particle rectangle. A fragment is inside the half when its interpolated corner coordinates add to at most one, allowing a small tolerance on the edge. The two clipped halves have the original vertices and normal. CPU directional light and dissolve opacity use the same inputs as the regular particle batch.

## Transport in dev.50

The vertex shader decodes the atlas UV at all four corners. Let A be the right angle at the upper left, B the upper right and C the lower left. Reconstruct D as B + C − A. This preserves affine interpolation with either native diagonal. Each normalized UV coordinate occupies the 1/2048 grid, with ten bits for a 1/1024 atlas cell and one bit for corner selection. The atlas coordinate is restored to the cell center. Each retained corner is within one pixel per axis on a 2048-wide atlas.

Tagged rectangles carry red 247, green 32 through 47, and alpha at least 128. The low green nibble and all eight blue bits encode two signed cross-axis displacements of up to 31 cells each. Alpha carries a high flag bit, three bits of opacity and four bits of brightness. The shader restores these values before lighting. A valid color signature, in-range displacements and matching UV grid are all required. Existing liquid and ripple tags have different red values. This private signature is a convention. An unrelated custom particle with all matching values could also be recognized.

The encoder chooses ordinary box faces for non-gray tints to preserve color, unrepresentable UV deltas and bodies exceeding the available budget. A 4096-rectangle ceiling reserves space for six faces per remaining body where possible. Cubes use ordinary faces directly.

## Live diagnostic history

Dev.47 passed 803 eligible callbacks and submitted 1,169,720 tagged faces. Gold appeared gray despite correct ordinary dirt textures. The v1 pack had stored payloads in exact float32 mantissas outside the normalized UV range. Dev.49 used two annotated normalized endpoints and an exact color marker on real fragments. Gold with particles_alpha and stone with particles_blend both appeared magenta, which identified the lit textured pair and UV precision loss. This observation cannot distinguish the exact native vertex storage format. Dev.50 uses the smaller normalized payload and a separate v2 pack identifier. Its delivery pack contains no diagnostic code.

## Private export and trial

Run the [private exporter](../tools/export_debris.py) last after any optional liquid, ripple and hull steps. The destination must be new.

```powershell
python -B tools/export_debris.py build/FPP-Hull-47r.zip build/FPP-Hull-50m.zip
```

The output preserves the entire previous ZIP comment after a new leading `FPP-tris-v2`. Four entry points redirect to private copies of the particle shaders. All other entries including the original shared particle files remain byte-identical after decompression. No source pack or exported assets belong in version control.

The fourth argument to `publishRender` defaults to false. Set it only when the selected active pack has a tick clock and the triangle tag. For a full FFT pack the tag precedes liquid, layered, ripple and wind tags in that order. The frame requires dimension zero. In that case `particles::triangles::prepareTagged(instances, skins, partial)` returns the same `particles::Build` consumed by the modern particle renderer. The builder appends whole-body box fallbacks into the same reserved vector. Other dimensions and regular packs use the normal batch. The diagnostics `triPasses` and `triFaces` count eligible particle callbacks and tagged rectangles submitted. Shader selection is sampled at startup. Restart after a pack change to avoid stale selection.

Check actual corner orientation, the visibility of very thin fragments and atlas detail on high-contrast wood or patterned blocks. Verify ordinary smoke, stock chips, liquids, ripples, damage overlay and changing dimensions separately. If the native renderer clamps or loses UV precision, switch back to the regular batch.

For the independent stock mesh trial choose `RenderMode::BlockPass` with shaders off. It draws true triangles through a local tessellator using the terrain atlas, Color, UV0 and particles_opaque, particles_alpha or particles_blend. This path does not use the tag shader. Earlier dark stock tests used older materials. The current direct mesh still needs a stock visibility and lighting check.

## Offline results

- [Geometry check](../tests/block-debris-triangles.cpp) passed MSVC C++20 /O2 /W4 /WX /fp:strict. The 29 non-uniformly scaled, rotating fragments produced 828 source triangles and 1656 clipped quads. Both areas were 8.60757296 square blocks. Tests compare the original mesh planes, matching vertices, atlas UVs, invalid inputs, marker separation and budget fallback.
- [Archive check](../tests/test_block_debris_export.py) verified source protection, re-export rejection, include and wrapper changes and unchanged unrelated data for FPP-Hull-47r, FPP-FFT-46, FPP-Foam-46c and FPP-Layers-46. Temporary test exports are removed on completion.
- [Offscreen WGL check](../tests/block-debris-gpu.cpp) on RTX 2080 Ti, driver 621.24, linked both expanded Overworld pairs for each pack. The Hull liquid variant compiled directly. Other inputs used test-only GLSL 430 compatibility aliases for legacy 3LR syntax. The readback used a minimal shader around the same decoder and clip code. On both diagonals all 4096 ordinary samples and the expected 2080 tagged samples including the diagonal passed coverage and UV checks. All 2048 encoded channel values survived IEEE half and 16-bit normalized conversions. Readback also verified restored brightness and untouched liquid and ripple colors. This check bypasses Bedrock and Arke.

```powershell
cl.exe /nologo /std:c++20 /MD /O2 /fp:strict /W4 /WX /EHsc /utf-8 /DNOMINMAX /DUNICODE /Iinclude /Isrc tests/block-debris-gpu.cpp /Fo:build/block-debris-gpu-test.obj /Fe:build/block-debris-gpu-test.exe
python -B tests/test_block_debris_export.py build/FPP-Hull-47r.zip build/FPP-FFT-46.zip build/FPP-Foam-46c.zip build/FPP-Layers-46.zip --gpu build/block-debris-gpu-test.exe
```

The first live dev.47 test showed grey fragments from a gold block twice under Arke. Keep this optional step disabled for play until texture coordinates are verified. The regular export omits it.
