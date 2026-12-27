# Snow terrain and tracks

## Evidence from the supplied 26.4 loaders

The supplied Fabric and Forge v190b disassemblies agree for ConfigSnow, SnowConfiguration, SnowSearcher, SnowChunkCreator, IChunk, ChunkContouring, WorldContouring, DualContouring, SnowWorld, its distance comparator, SDF, SDFBoxRound and the camera mixin. The profile lists Java snow, snow_block and powder_snow. Its snowChunkSize maps to quality 0, snowType 0 enables rounding, snowSmoothShading and grassSnowy are true, thickness is zero and snowLOD2 is 4.0.

- Java's snow layer uses the number of occupied voxel rows rounded up. Bedrock snow_layer provides the visual layer height, while snow and powder_snow are full. Two or four samples per axis mean 32 or 64 voxels across each 16-block section. Active non-layer Java snow blocks are filled. The Java SnowyBlock.SNOWY check additionally requires a true snowy state. The portable classifier accepts an explicitly verified state. The native adapter checks the block above grass, podzol and mycelium and accepts the snow materials in the reference tag.
- Rounded leaves average edge zero crossings. Cube mode uses cell centers. Smooth normals use signed-density gradients. The existing mesh builder falls back to the face normal on degenerate gradients. Java samples a wider gradient and ultimately falls back to up.
- Smooth, rounded meshes offset the vertex along its normal by snowThickness × 0.5 blocks at both qualities. Java doubles thickness in the 4× grid before scaling back to block units. Flat shading and cube mode omit this displacement.
- The level selector uses 130, 190 and 300 voxel distances to the section center multiplied by snowLOD2. At the profile value 4.0 the section transitions are 260, 380 and 600 blocks for quality 0, and 130, 190 and 300 blocks for quality 1. Bedrock uses those distances to simplify eligible flat snow, keeping the full boundary samples. Steep edges, tracks and noisy offset surfaces keep their detail. This preserves shared edges between different resolutions. It differs from Java’s octree and seam builder.
- The Java light sampler averages nonzero bytes in a 3³ block neighborhood, separately for the two light nibbles. The native adapter reuses stock terrain vertex colors and secondary UVs. Java's third-person camera clamp uses a backwards ray limited to six blocks. The portable limit is min(original, hitDistance × (0.9 − margin)). Rounded smooth geometry uses margin 0.75 × thickness at low quality, 0.5 × thickness at high. The local third-person camera tests snow along the backward path. In dev.57 it shortened 3,480 of 24,808 eligible rays.

## Entity tracks and edits

Java checks rendered living entities every 0.1 s. Its initial distance test uses three times the square of snowTrackDistance. It then sorts shifted voxel-space centers by squared camera distance and selects up to snowTrackEntities. The supplied defaults are 48 blocks and six entities. The body transform passes yBodyRot directly to JOML rotation, shifts the center by half a voxel and uses a rounding radius of one tenth of a block. Player priority is set only when density decreases. The existing native SnowTracks samples every second client tick and places a 2,048-read budget and 4,096-block ceiling on the result.

SnowUpdates.h validates a copied API snapshot and computes changes to active density values only. Every affected block contributes a one-block halo intersected with each 16³ section it touches. Changes merges overlapping boxes per section, favors player edits and preserves failed submissions for retry. SnowTerrain.h reads a complete local halo before emitting. Missing terrain, stale coordinates, layer differences or resolution differences cannot silently reuse stale track density.

## Opt-in client path

Set `renderSnow` to true in `snow-render.json` and restart. Choose grid quality in `snow.json`, and thickness, smooth shading, shape, snowy ground and distance in `snow-shapes.json`. Call updateSnowRenderer(dimension, eye) on the level thread after publishing the snow snapshot. Call updateSnowRenderer(nullptr, {}) at reset. Honor disableSnowRenderer() failure on unload. The adapter publishes immutable snapshot pointers to terrain jobs. It asks the current dimension's RenderChunkCoordinator to mark at most four affected regions dirty per tick. It does not edit world blocks or request full terrain rebuilds. Already cached sections may need re-entry after changing the renderer setting.

The BlockTessellator::tessellateInWorld hook obtains the original block's geometry first. It accepts non-indexed quad lists of at most six axis-aligned face rectangles with matching channel counts, local coordinates and face metadata. A face absent from the original block does not supply texture or light data. Near a track, a newly exposed side can use the snow top's atlas and winding with a vertical projection. Missing floor and ceiling faces remain culled. SnowFaces.h matches winding and bilinearly maps primary atlas coordinates onto the new faces. Terrain colors, secondary UVs, tangents and material flags use the nearest original corner. Normals, centroids and bounds are updated where supplied. The base material now supplies an exposed top face where carving uncovers solid support. External shader tangents, lighting and newly exposed side faces can still differ from Java.

Check snowRendererStats() in an isolated snowy area. Compare seen and replaced against layoutSkipped, shapeSkipped, dataSkipped and regions. The final five fields report the most recently inspected mesh mode, positions, tessellator count, index count and quad metadata length. Keep stock rendering if a layout does not match. Check both resolutions, a one-layer strip, a full snow block, powder snow, a roof, shoulder-height edges, an X/Z section boundary, walking and running, several moving entities, placement, removal and dimension re-entry with and without shaders.

## Offline verification

MSVC C++20 /W4 /WX /fp:strict passed tests/snow-terrain.cpp with 64 paired boundary meshes, tests/snow-updates.cpp with 20 walking samples, actor selection, overlap, removal and bounded dispatch, and tests/snow-faces.cpp with 64 projection combinations. The pinned client headers passed clang-cl /Zs. This does not confirm that live Bedrock supplies the accepted layout or that geometry, seams and lighting appear correctly.

## First client check

In dev.28 the opt-in renderer processed 53,330 snow calls and replaced 52,067. The view hook changed 2,712 of 8,744 frames with all precipitation definitions available. A one-layer strip deformed on contact, but there were holes next to the support, a dark band and sharp full blocks in both stock graphics and the local Bliss adapter. Keep snow rendering disabled by default pending further checks.

In dev.29 the direct cube path changed a full snow block from 20 to 64 vertices. A neighboring layer went from 12 to 32. The support gap and the original black stripe disappeared after correcting the block path and side projection. A fully compressed layer can still leave a thin exposed edge. The renderer remains opt-in.

## Terrain checks through dev.61

Tests ran in Bedrock with a locally adapted Bliss 3LR shader. The snow renderer is optional.

- Rounded and cubic rows over stone showed the snow edge and the underlying surface. The 4× rounded run used thickness 0.1. Removing a layer over grass exposed green grass between two snow-covered areas. A return trip from 771 blocks away preserved that edit and cleared the old track.
- Controlled walk and run impulses left continuous tracks across a seven-block strip. Two groups of seven pigs were held over fresh snow for seven seconds each. With the spectator at opposite ends, six depressions remained each time. The untouched end changed with the camera.
- The reference rounded box from both v190b loaders produced the same 778,752 signed samples. The test uses two resolutions, half-widths 0.3 and 0.45, four body angles and two movement speeds. The portable implementation matched every sample. This compares the density calculation independently of Bedrock entity movement.
- At 4× with distance scale 0.5, 43 sections moved closer and 45 farther. At 2× with scale 0.25, 41 moved closer and 39 farther. Both used all four detail levels. These temporary scales put transitions below cloud height. The normal scale is 4.0. A separate mesh test covered 4,480 mixed-detail section pairs.
- The per-worker cache served 17,186,959 of 22,619,196 neighbor samples at 4× and 13,469,017 of 17,719,236 at 2×. Those figures measure avoided block lookups. They do not measure frame rate.
- Original block geometry stayed in use on 30 unsupported shapes in the 4× run and 269 at 2×. No missing data or vertex layout rejections were reported in either run. This is a local client check. Other shaders, remote players and unsupported block shapes need separate validation.
