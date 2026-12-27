# Snow terrain and tracks

## Evidence from the supplied 26.4 loaders

The supplied Fabric and Forge v190b disassemblies agree for ConfigSnow, SnowConfiguration, SnowSearcher, SnowChunkCreator, IChunk, ChunkContouring, WorldContouring, DualContouring, SnowWorld, its distance comparator, SDF, SDFBoxRound and the camera mixin. The profile lists Java snow, snow_block and powder_snow. Its snowChunkSize maps to quality 0, snowType 0 enables rounding, snowSmoothShading and grassSnowy are true, thickness is zero and snowLOD2 is 4.0.

- Java's snow layer uses the number of occupied voxel rows rounded up. Bedrock snow_layer provides the visual layer height, while snow and powder_snow are full. Two or four samples per axis mean 32 or 64 voxels across each 16-block section. Active non-layer Java snow blocks are filled. The Java SnowyBlock.SNOWY check additionally requires a true snowy state. The portable classifier accepts an explicitly verified state. The native adapter does not infer this state from grass alone.
- Rounded leaves average edge zero crossings. Cube mode uses cell centers. Smooth normals use signed-density gradients. The existing mesh builder falls back to the face normal on degenerate gradients. Java samples a wider gradient and ultimately falls back to up.
- Smooth, rounded meshes offset the vertex along its normal by snowThickness × 0.5 blocks at both qualities. Java doubles thickness in the 4× grid before scaling back to block units. Flat shading and cube mode omit this displacement.
- The level selector uses 130, 190 and 300 voxel distances to the section center multiplied by snowLOD2. At the profile value 4.0 the section transitions are 260, 380 and 600 blocks for quality 0, and 130, 190 and 300 blocks for quality 1. The adapter keeps a uniform grid. The selector is tested independently and does not implement reduced octrees or multi-resolution seams.
- The Java light sampler averages nonzero bytes in a 3³ block neighborhood, separately for the two light nibbles. The native adapter reuses stock terrain vertex colors and secondary UVs. Java's third-person camera clamp uses a backwards ray limited to six blocks. The portable limit is min(original, hitDistance × (0.9 − margin)). Rounded smooth geometry uses margin 0.75 × thickness at low quality, 0.5 × thickness at high. A snow raycast and camera hook are pending.

## Entity tracks and edits

Java checks rendered living entities every 0.1 s. Its initial distance test uses three times the square of snowTrackDistance. It then sorts shifted voxel-space centers by squared camera distance and selects up to snowTrackEntities. The supplied defaults are 48 blocks and six entities. The body transform passes yBodyRot directly to JOML rotation, shifts the center by half a voxel and uses a rounding radius of one tenth of a block. Player priority is set only when density decreases. The existing native SnowTracks samples every second client tick and places a 2,048-read budget and 4,096-block ceiling on the result.

SnowUpdates.h validates a copied API snapshot and computes changes to active density values only. Every affected block contributes a one-block halo intersected with each 16³ section it touches. Changes merges overlapping boxes per section, favors player edits and preserves failed submissions for retry. SnowTerrain.h reads a complete local halo before emitting. Missing terrain, stale coordinates, layer differences or resolution differences cannot silently reuse stale track density.

## Opt-in client path

SnowRenderer.cpp is uninstalled by default. Start with enableSnowRenderer(style) and the same quality used by SnowTracks. Call updateSnowRenderer(dimension, eye) on the level thread after publishing the snow snapshot. Call updateSnowRenderer(nullptr, {}) at reset. Honor disableSnowRenderer() failure on unload. The adapter publishes immutable snapshot pointers to terrain jobs. It asks the current dimension's RenderChunkCoordinator to mark at most four affected regions dirty per tick. It does not edit world blocks or request full terrain rebuilds. Already cached sections may need re-entry after changing the renderer setting.

The BlockTessellator::tessellateInWorld hook obtains the original block's geometry first. It accepts non-indexed quad lists of at most six axis-aligned face rectangles with matching channel counts, local coordinates and face metadata. A face absent from the original block does not supply texture or light data. Only represented orientations are emitted. SnowFaces.h matches winding and bilinearly maps primary atlas coordinates onto the new faces. Terrain colors, secondary UVs, tangents and material flags use the nearest original corner. Normals, centroids and bounds are updated where supplied. Native lighting and shadow behavior still require visual comparison. Full removal of a completely carved block, custom snowy grass, external shader tangent generation and hidden faces newly exposed across blocks remain limitations.

Check snowRendererStats() in an isolated snowy area. Compare seen and replaced against layoutSkipped, shapeSkipped, dataSkipped and regions. The final five fields report the most recently inspected mesh mode, positions, tessellator count, index count and quad metadata length. Keep stock rendering if a layout does not match. Check both resolutions, a one-layer strip, a full snow block, powder snow, a roof, shoulder-height edges, an X/Z section boundary, walking and running, several moving entities, placement, removal and dimension re-entry with and without shaders.

## Offline verification

MSVC C++20 /W4 /WX /fp:strict passed tests/snow-terrain.cpp with 64 paired boundary meshes, tests/snow-updates.cpp with 20 walking samples, actor selection, overlap, removal and bounded dispatch, and tests/snow-faces.cpp with 64 projection combinations. The pinned client headers passed clang-cl /Zs. This does not confirm that live Bedrock supplies the accepted layout or that geometry, seams and lighting appear correctly.

## First client check

In dev.28 the opt-in renderer processed 53,330 snow calls and replaced 52,067. The view hook changed 2,712 of 8,744 frames with all precipitation definitions available. A one-layer strip deformed on contact, but there were holes next to the support, a dark band and sharp full blocks in both stock graphics and the local Bliss adapter. Keep snow rendering disabled by default pending further checks.

In dev.29 the direct cube path changed a full snow block from 20 to 64 vertices. A neighboring layer went from 12 to 32. The support gap and the original black stripe disappeared after correcting the block path and side projection. A fully compressed layer can still leave a thin exposed edge. The renderer remains opt-in.
