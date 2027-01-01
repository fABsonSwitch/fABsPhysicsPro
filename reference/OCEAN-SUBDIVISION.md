# ID 11 · Bedrock water mesh adaptation

The supplied v190b Fabric and Forge logic is documented in [TESSELLATION.md](TESSELLATION.md). The local Java profile has tessellation off with a 64-block distance. The new adapter defaults to inactive. It uses Bedrock’s terrain mesh and the existing water shader. It adds no independent hook, patches, new shader stages, asset files or second draw.

## Diagnostic evidence

The r31q integration reported 744,122 supported samples and 731,550 marked horizontal faces, all upward. The captured mesh was mode 1, begin 1020, positions and count 1024, limit 4294967295, no indices, 256 face metadata records, channels 69, flags 5, last face 0, order 1342, facing 6, two-sided 1. This confirms a candidate layout for the adapter. It does not establish successful subdivision or drawing.

[OceanQuadProbe.h](../src/OceanQuadProbe.h) contains the optional read-only observer and the layout and winding predicates. Call `observeOceanQuads(tess,count,pos)` after the clearance loop to record samples. Retrieve a snapshot via `oceanQuadStats()`. Concurrent writers skip contended diagnostic samples. Channel coding uses two bits per stream in order UV0, UV1, UV2, colors, normals, tangents, bone IDs, geometry, PBR texture indices and MERS. A value of 1 indicates one value per vertex and 2 indicates a nonempty mismatch. Flags encode face metadata, index phase, then active tessellation. Winding digits are 1+X+2Z.

## Integration

Include [OceanTessellator.h](../src/OceanTessellator.h) wherever the worker and level tick callbacks reside. The header includes the probe.

1. In the water worker capture `size_t const beforeCount=tess.mCount,beforeInfo=tess.mQuadInfoList->size();` along with the existing pre-call position count, before calling the original method.
2. After the regular clearance pass and optional observer call, use `if(result) subdivideOceanQuads(tess,count,pos,*mRegion,beforeCount,beforeInfo);`. Keep the existing region null guard.
3. Once per client level tick with the camera dimension and eye known, call `updateOceanSubdivision(dimensionHere,eye,enabled,64);`. Gate it on user opt-in, the supported water shader pack and active ocean physics. Call with a null dimension when the world is absent and `updateOceanSubdivision(nullptr,{},false);` on disable. A previously cached mesh is retained until a terrain rebuild or reload.
4. `oceanSubdivisionStats()` reports eligible and replaced source face counts, additional vertices, skipped layout or budget cases, and requested section refreshes. Distance and fully dry weight rejection are expected and do not increment skipped.

## Bounded adaptation and limitations

- The guard requires an unindexed quad list, a complete count, metadata per face, full UV0, UV1 and color streams, no other populated streams, and the observed upward water orientation. Slopes, unsupported layouts and excess candidates remain unchanged.
- [OceanSubdivision.h](../src/OceanSubdivision.h) uses the existing Java edge levels on section-local unmoved unit faces. Interior near-water faces reach 4 × 4. Equal opposing edges use quads. Unequal edges use cached transition patterns. Neighbouring triangles share a quad when they meet on its diagonal and form a convex face. An unpaired triangle repeats its last vertex to give the second half zero area. Section perimeter edges stay at one segment to preserve agreement between asynchronously rebuilt sections. An edge with no displacement at either endpoint stays coarse.
- [OceanQuadStreams.h](../src/OceanQuadStreams.h) reserves all streams before writing. It preserves neighboring original faces, appending additional faces at the current end. Vertex and texture bounds remain within the original face. UVs and light coordinates use bilinear interpolation. Color and clamped depth are interpolated and rounded to bytes. Original corners are preserved. The metadata centroid is recomputed for each subface. A total above 65,532 vertices or the native limit leaves that operation untouched.
- The worker snapshots the camera per terrain task. A 4,096-entry table tracks observed water sections. A level tick examines up to 512 entries and requests at most two loaded section refreshes. Movement within a transition band needs eight blocks of camera change to refresh. The Java hardware path updates per frame. Changes may take several ticks, and early meshes created before activation or evicted table entries may persist until a natural rebuild.
- The base mesh stays flat before shader displacement, including shadow geometry. A separate displaced shadow path is unverified. Check the repeated-triangle encoding at distance transitions, section edges, UV seams, under-surface rendering, time to rebuild near water and performance before enabling broadly.

## Checks

MSVC C++20 /O2 /W4 /WX /fp:strict passed [ocean-subdivision.cpp](../tests/ocean-subdivision.cpp) across all 256 supported edge combinations, the camera tracker and limits. [ocean-streams.cpp](../tests/ocean-streams.cpp) verifies a two-face rewrite around a preserved sibling using synthetic streams. Both are in [Test.ps1](../tools/Test.ps1). A standalone clang-cl syntax check instantiated the full adapter against the pinned 26.60.14 client headers. These checks do not run the game.

## Client measurements

In r32 set `oceanTessellation` in `config/ocean-detail.json` and restart with a tagged shader export selected. The default is false and the distance defaults to 64 blocks (16–512). Without a supported export the option is inactive.

At 3440×1440 with Bliss 3LR and the 128 FFT export, a trip from the origin to 71 blocks away, back across the distance threshold and underwater produced 1,198,369 eligible faces, 91,789 replacements and 5,137,312 additional vertices across successive rebuilds. The adapter skipped zero stream layouts and requested 598 section refreshes. A narrow strip of scenery and a stale glass wall appeared after editing and removing a 33-block wall. Both disappeared on shader reload. Repeating the edit cleared the wall normally. The cause remains open. These totals are cumulative. They do not measure simultaneous vertex count or frame cost.

At the 64-block setting, r46 recorded 835,944 eligible faces, 37,154 replacements and no skipped layouts. r47 with subdivision disabled visited the same three positions at 39, 64 and 71 blocks from the test platform. The surface remained visible and animated in both runs. A short-lived strip of scenery at the edge of the water was visible even with subdivision off. These were separate sessions with different wind and fog. They cannot establish pixel identity or isolate the cause of the strip.
