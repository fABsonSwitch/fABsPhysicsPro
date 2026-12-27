# ID 06 · Splash contact with solids

The supplied Fabric and Forge v190b classes agree on regular and small spray. Both use the 26.4 particle collision path. These findings cover the two styles emitted by the boat and water-entry code. Explosion spray has its own extra air check and is outside this adapter.

## Reference trace

- `net.diebuddies.physics.ocean.OceanSplashParticle.tick` advances roll, delegates to the base tick and removes the particle when grounded. `SmallOceanSplashParticle` inherits that behavior.
- `net.minecraft.client.particle.Particle.setSize` centers the box on X and Z with its bottom at Y. Width and height are 0.08 blocks for regular droplets and 0.035 for small droplets. Render size is independent.
- Each active `Particle.tick` subtracts 0.04 × gravity from Y speed, moves, then multiplies speeds by 0.96f. `Particle.move` resolves blocks through `Entity.collideBoundingBox` with an empty entity list and a position context. Collision is skipped at squared speed ≥10000.
- `Direction.axisStepOrder` resolves Y first and then the larger horizontal component, X first on ties. Each clipped horizontal speed becomes zero. An upward hit preserves vertical speed. A request of magnitude at least 1e−5f on Y with actual movement below 1e−5f latches a stop for the remaining life. Any clipped descent grounds the drop. The shape comparison tolerance is 1e−7.
- There is no ordinary spray expiry rule for touching a fluid or brushing a wall. A generic expiry on first contact would lose wall slides and ceiling behavior.

## Optional integration

1. After `tools/export_effects.py` finishes its dictionary, call `files.update(contact_files(files))` from `tools/splash_contact.py`. This adds `particles/ocean_splash_contact.json` and, when using the private sprite set, four `ocean_splash_0_contact` through `ocean_splash_3_contact` variants. The helper emits only new effect definitions. Each reuses its selected original texture, roll, scale, tint, opacity and lighting.
2. In the client tick, when the visible dimension exists, construct one `physics_pro::spray::Batch` and one `physics_pro::spray::BlockQuery` from `dimensionHere->getBlockSourceFromMainChunkSource()`. Include `SplashBlockQuery.h`. Keep both local to that tick and dimension. Avoid constructing a query for a missing camera.
3. Select the original sprite as usual, then check its matching alternate in the particle effect group. Cache availability per tick. If present and enabled, call `auto path = batch.forecast(splash, style, query);`. Only when `path && path->changed`, call `spray::bind(*path, style, set);` with the existing MoLang setter and choose the matching alternate. Submit just one particle. Reuse the original effect if unavailable, unchanged, invalid or over budget.
4. The 24 extra values hold vertical samples, horizontal stopping ticks and distances, and a separate expiration time. The full visual lifetime remains intact. The shader-independent parametric path interpolates a partial final horizontal step and holds a stalled path. No per-frame world access or particle mutation is needed.

## Limits and verification

A batch permits up to 256 forecasts, eight SDK queries, 64 retained collision boxes per query, and 19 ticks per forecast. Each query covers at most 768 cubic blocks, up to 16 along any axis. Reuse requires full containment. The SDK owns the number of shapes returned to the scratch vector before overflow detection. Missing chunks or excess shapes fall back to free flight. Sweeping all downward motion separately keeps the search conservative after an interrupted ascent.

A static Bedrock shape snapshot can differ from Java's position-dependent shape rules and moving blocks. The native API uses `hasChunksAt(area, false)` then `fetchAABBs(shapes, area, false)`. Its actual fluid and partial-block results and MoLang execution need game verification.

`tests/splash-collision.cpp` passed MSVC C++20 /O2 /W4 /WX /fp:strict. The adapter instantiated in a standalone clang-cl syntax check against the 26.60.14 client headers. `tests/test_splash_collision.py` checked the original effect plus both supplied JAR sets, all 19 interpolation intervals, preserved appearance and duplicate rejection.

In a disposable world, compare identical regular and small sprays in free water, beside a wall, under a low ceiling and over a slab. Verify a wall slide, a ceiling stall, immediate expiry at the predicted ground tick and continued travel across open water. Check alternate IDs and variable expressions in content logs. Repeat without the extra effects and confirm the original pack still works.
