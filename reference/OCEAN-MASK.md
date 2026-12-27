# Cached surface mask

[OceanMask.h](../src/OceanMask.h) supplies per-column water weights to the [classic sampler](CLASSIC-OCEAN.md). This implementation owns no game resources. Its tests use synthetic columns. Visible water and shoreline parity remain open.

## Calling convention

Use one mask per active world, dimension and top water block Y. Discard it or call clear() on world exit. Pass world block coordinates, including negative values. The center should follow the camera. The visible radius is a horizontal square half-width in blocks. The callback receives a full column position with the layer Y.

```cpp
using namespace physics_pro::classic;
OceanMask mask;
// Repeat on the simulation side while this water layer is active.
auto const probes=mask.update(cameraX,cameraZ,layerY,64,readColumn,512,32);
if (mask.ready() && mask.revision()!=publishedRevision) {
    // Copy visible results to an owned snapshot before sharing with a renderer.
    auto const weight=mask.vertex(vertexX,vertexZ);
    auto const dy=vertexHeight(clock,vertexX,vertexZ,anchorX,anchorZ,weight);
    auto const contactWeight=mask.texture(boatX,boatZ,boatY-layerY);
}
```

The example uses a local budget of 512 column callbacks per update. This is a caller choice, not a JAR constant. The budget counts columns. A single column can require multiple Bedrock block reads. A new radius-64 mask at range 32 contains 199 × 199 columns. At 512 callbacks, a stationary camera requires 78 updates for full coverage. Center-first fill gives usable inner results earlier. Unknown areas act as conservative obstacles. Keep the previous published geometry where appropriate while preparing new data. Read calls do not fetch world data or mutate cache state. The same object must never be edited concurrently with readers.

* The callback may return an integer clearance or an OceanColumn. Zero means missing or dry. A positive value is the minimum clear distance downward through water and upward through air, limited by the range. OceanColumn additionally accepts flowing and waterlogged flags, plus optional separate depth and overhead clearance for the CPU gates. If either optional value is omitted, the minimum clearance is used instead.
* The optional measureColumn helper accepts signed water levels as used by OceanProcessor. Air is 0, solid or unavailable is −1, waterlogged is −2, water is 1 through 8. Its visible argument is the caller's top-face eligibility result. It checks opposing horizontal water-level drops for flow and samples both vertical directions. Block-state translation and actual face visibility require the native adapter. Avoid forcing chunk loads.
* invalidate(x,z) marks one column for rereading. invalidateChunk(chunkX,chunkZ) accepts integer chunk coordinates. Recheck affected neighbors when their flow or visibility depends on a changed column. A chunk load needs invalidation even if the prior lookup returned an unloaded result. Run update after a batch of changes and before publishing. A budget of zero publishes conservative filtered results for unresolved columns. A changed layer, search range or radius automatically rebuilds the required window. Radius is limited to 512 for local memory use. The Java range slider runs from 2 to 96.
* A positive filtered weight does not determine geometry eligibility. Use hasWater for the surface block and vertex for each corner, including the positive X and Z edges. Flowing corners return −1 to suppress ripple displacement. Waterlogged source surfaces can be present with zero wave influence. The CPU texture path uses per-corner depth and height checks and bilinear interpolation at double precision positions, with verticalOffset in blocks relative to the top block Y.
* Geometry can retain the filtered weights until revision changes. The ocean clock must still advance on every simulation interval. Never freeze the wave height into a static terrain buffer as a substitute for ongoing animation.

## Reference and performance

OceanProcessor.getWaterDepthAndHeight caps the first air obstruction and first non-water depth at the configured range. OceanLayer.generateMesh builds a solid mask and a depth mask. OceanLayer.blur propagates the maximum value minus one in both directions on both axes. Each edge is seeded with at least the respective range minus one. Propagation distributes over maximum, so the cache combines the two fields before sweeping and uses the larger edge seed. Each dirty row is rescanned horizontally. Only changed horizontal peaks require vertical rescans. The shader vertex path uses the exact normalized value. The CPU texel path quantizes through 256/range and divides the remaining byte by 255. The proxy's top and bottom gates apply before interpolation.

The window includes the radius, a full search halo, two tap columns and four extra columns of drift allowance. A stationary or slightly moving camera reads zero unchanged columns. A larger move retains all overlapping columns and scans new strips. The bounded window treats missing neighbors as obstructions. Java's full ocean surface can extend beyond this local area. Only the inner requested radius plus its immediate corner taps is intended for rendering.

From a Visual Studio x64 PowerShell developer shell, in the project root, run the following.

```powershell
New-Item -ItemType Directory -Force build/ocean-id01 | Out-Null
cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Isrc /Iinclude tests/ocean-mask.cpp /Fo:build/ocean-id01/ /Fe:build/ocean-id01/ocean-mask.exe
./build/ocean-id01/ocean-mask.exe
```

The native test passed 52,020 exact comparisons against two independently filtered fields at nine ranges from 2 to 96. Moving-window comparisons matched 166,410 vertex weights from cold rebuilds. Additional cases cover signed coordinates, ceiling and depth gates, waterlogged and flowing surfaces, column and negative chunk invalidation, partial fills and world changes. The synthetic radius-64 camera moved one block on each of 1,000 updates with one explicit column invalidation per update. The rolling mask read 246,999 columns. Rebuilding from scratch on each step would read 39,601,000. The measured run took 77.9 ms including ten fresh comparison builds, using a cheap mathematical read callback. This does not measure Bedrock I/O or rendering.

## Terrain workers

[OceanTile](../src/OceanTile.h) filters water corners during chunk construction. At each corner the required clearance is the minimum of raw column clearance plus Manhattan distance, capped at 32. Moving one block changes this minimum by at most one. Completed neighboring corners therefore bound the next search. In each horizontal strip the worker remembers the first unvisited radius and the lowest cost found. Later searches extend that radius only as needed. Shallow or isolated samples retain the nearest-first scan. The cache belongs to one worker and resets on a change of owner, section, layer or a repeated block.

[The tile test](../tests/ocean-tile.cpp) compares 163,840 corner values with the independent rolling mask. It checks shuffled visits, adjoining section edges, layer changes and deep/shallow rebuilds. An open 16×16 section must visit exactly 4,257 distinct columns including the search halo. These checks cover meshing work. Shading, liquid filtering and display throughput have separate costs.
