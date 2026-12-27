# IDs 55–57 · Portable liquid simulation

Both supplied 26.4 v190b archives have matching SHA-256 across all 18 liquid compute shader entries. The CPU implementation uses original C++ and does not bundle them. This is a separate simulation from ocean waves and ordinary water blocks.

## Client integration

Own one [liquid::ClientSimulation](../src/client/LiquidSimulation.h) on the client level thread. Call once per unpaused 20 Hz level tick. Feed a real use-button state and UI gate. The helper reads the local player's held items and vanilla block hit. It never consumes the action, places a block or installs a hook.

```cpp
auto stats = simulation.tick(player, frame, volume,
    [&](liquid::Contact contact, Vector worldPosition) {
        // Collect water and magma contacts for this client.
    });
simulation.positions([&](liquid::Instance const& point) {
    // Copy previous, position, radius and id into an owned render snapshot.
});
```

Call `simulation.clear()` when disabled or leaving the world. A dimension change also resets all state. A held use action produces one edge. With a stick in either hand and sneaking, prefer removing the source beside the hit face, then the one at the hit block, otherwise create an outlet in the adjacent cell. A miss uses the nearest inflated source box along six blocks of view. Up to 32 local sources are admitted. Source positions and outlets are available through `active()`.

[LiquidSources.h](../src/LiquidSources.h) invokes the controller's initial 32 × amount and subsequent 13 × amount admissions. The default amount of four gives 128 startup particles plus 52 per fixed step. A client tick runs two 25 ms steps. [LiquidFlowAudio.h](../src/LiquidFlowAudio.h) receives only admitted counts. [Flow audio notes](LIQUID-FLOW-AUDIO.md) describe volume, registration order and delayed playback. The initial anchor can add a second active audio key.

[LiquidSinkRipples.h](../src/LiquidSinkRipples.h) optionally groups water contacts by block. A sink object with a `finishStep()` member receives that callback after each 25 ms step. Use `groups.drain(findLayer, emit)` there. The layer callback receives the contact mean and returns an optional matching block Y. Forward only resulting radial events to the existing Surface queue. The group limit is 256 cells per step. Magma contacts are separate.

## Numerical scope

- [LiquidSolver.h](../src/LiquidSolver.h) uses source-centered disc emission, the observed integer hash and jitter, 3.2 blocks/s launch, default gravity −9.81, 6–9 s initial lifetime, and 1 s shrink time. All internal positions are local floats. Returned positions are absolute doubles. Render radius is particle radius × 1.62 × remaining shrink fraction. Motion history is rejected after a 1.2-block discontinuity.
- The 0.075 default particle radius determines spacing, mass, smoothing radius and pressure coefficients. A hashed 27-cell neighborhood is built after integration. Two position-based fluid iterations evaluate the poly6 density, spiky gradients, constrained lambda, fourth-power artificial pressure and bounded correction. Neighbor acceptance stops at 192. Final velocity uses projection limiting, viscosity history, damping, contact tangential response, normal stabilization and a 24-block/s cap.
- [LiquidCollision.h](../src/LiquidCollision.h) supports static unit voxels, swept sphere correction, neighbor-expanded collision bounds, independent pressure correction and water/magma sink detection. The client surface check uses six neighbors. Loaded-cell results are cached for one tick. Missing chunks retire intersecting particles without creating sink events. No world objects cross the simulation boundary.
- Bedrock's adapter uses material-based full voxel occupancy. Partial block boxes, oriented dynamic colliders, rigid-body impulses, worker dispatch and compute-grid compaction order remain outside this implementation. CPU particle ordering can differ from GPU atomic scatter. The adapter outputs all live instances to the caller. See [optional Bliss rendering](LIQUID-RENDER.md).
- The inspected profile requests 5,242,880 particles, with a Java backend maximum of 4,194,304. The portable solver's default is 4,096. The dev.37 native adapter selects 3,072, about 1.48 seconds at one steady source. It overwrites the oldest particles when full. Staging stays limited to 131,072 requests per step. The CPU path compacts dead entries immediately.

## ID 56 settings audit

For the supplied v190b Fabric and Forge builds, LiquidSettingsScreen, LiquidComputeConfig, AbstractLiquidComputeBackend, LiquidVoxelWorldBridge, WaterController and LiquidComputeSystem matched byte for byte. ConfigClient differed across loaders. Its resetLiquidSettings instructions and liquid defaults matched each other and the local Fabric 26.4 profile. The native liquid runtime now consumes [ClientUseFrame](LiquidClient.md) as `frame` above.

| Setting | Java reset | Java slider | Effective behavior |
|---|---:|---|---|
| Amount | 4 | 1–256 step 1 | 32 × amount initially, then 13 × amount per step. Native 0 remains available for legacy configs. |
| Size | 0.075 | 0.020–0.25 step 0.005 | Backend minimum 0.025. Collision radius uses 0.72 × size and drawing uses 1.62 × size before shrinking. The surface filter now receives the clamped size. |
| Lifetime | 6 s | 0–100 step 0.1 | Base plus uniform variance, at least effective shrink time plus 0.05 s. |
| Variance | 3 s | 0–30 step 0.1 | Added to lifetime, never subtracted. |
| Shrink | 1 s | 0–10 step 0.1 | Backend minimum 0.05 s. Radius scales linearly with remaining life below this time. |
| Viscosity | 0.08 | 0–1 step 0.01 | History blend capped at 0.35. Damping is 0.9985 − 0.012 × viscosity within the slider range. |
| Friction | 0.3 | 0–1 step 0.01 | Tangential projection response is max(0, 0.6 − friction). Values above 0.6 reach the same zero response. |
| Maximum particles | 5,242,880 | 262,144–4,194,304 step 262,144 | Java backend caps at 4,194,304. Bedrock uses a separate 1–4,096 CPU budget, default 3,072. |

Density is fixed at 1,000. Particle spacing is 1.4137931 × size, mass is density times spacing cubed and smoothing radius is 2.689655 × size. Pressure coefficients scale with the square of size / 0.145. There is no separate density slider. Native validation accepts Java slider endpoints and retains older nonnegative shrink and lifetime values outside the slider ranges. A small CPU budget can retire droplets well before the configured lifetime.

[LiquidRange.h](../src/LiquidRange.h) follows LiquidVoxelWorldBridge.updateDynamicRange, insideCache and rescanCell. Terrain queries are bounded around registered source cells, including the initial spawn anchor and retained source positions. Start at 24 blocks, add floor(active seconds × 24), round up to a multiple of 8 and cap at 64 horizontally and 32 vertically. Terrain outside that volume contributes no collision. This is independent of the 32-block Bliss marker cutoff. The CPU implementation samples loaded voxels on demand and has no asynchronous rebuild stalls. It retains up to 256 removed origins while droplets remain and clears them when drained. Java can retain an additional cached set while rebuilding. The renderer and live solver budgets are unchanged.

[liquid-settings.cpp](../tests/liquid-settings.cpp) checks slider endpoints, invalid values, the 0.020 surface path, size-dependent coefficients, velocity damping, tangential response, minimum lifetime, variance, admission versus retention limits, every fixed step of range expansion through saturation, retained origins and reset. These checks passed alongside the client, use, solver, collision, surface and flow audio suites under MSVC C++20 /W4 /WX /fp:strict. Client syntax passed against LeviLamina 26.60.14. Full native linking and visual validation of extremes remain open.

## Tests

### Direction, fixed steps and overload (Fabric v190b 26.4)

`LiquidSourceInput.handleClientRightClick` places the source in the cell adjacent to the clicked face. `WaterController` subtracts that direction to obtain the emission cell. The Bedrock hit order Down, Up, North, South, West, East maps to Java outlet codes 3, 2, 5, 4, 1, 0. The default radius gives a center offset of 0.5594 blocks along that face normal. The perpendicular disc offsets use the two cross products in `pbf_emit`. Seed zero gives local disc coordinates approximately −0.072559 and 0.350834, normal launch speed 3.275744 blocks/s and lifetime 6.521261 seconds.

`PhysicsWorld` constructs its dynamics world with a 0.025 s fixed interval. `LiquidComputeSystem.update` passes 0.025 s to the backend. At 20 client ticks per second, each tick advances two steps. With default settings and gravity isolated, the first step emits outward, then the starting wall's velocity band caps the normal component at 2 blocks/s. The lateral component survives with damping. A wall ahead clips inward speed to zero. `pbf_integrate` and `pbf_apply` keep tangential travel during sweeps. Water and magma exhaust a particle on the first qualifying sink contact.

`AbstractLiquidComputeBackend.emitQueuedParticles` clips the combined input to the newest entries **before** assigning slots and random sequences. The CPU formerly advanced the cursor and sequence for requests displaced by later outlets in the same step. The regression reproduced the wrong identities and lifetimes with eight requests sharing five slots. The solver now replays only oversubscribed multi-batch steps from the initial cursor and sequence before integration. Immediate enqueue previews remain provisional. The retained simulation matches an explicitly trimmed queue at starting cursors 0, 2 and 4, including the next step. Accepted audio counts and the CPU retention policy stay unchanged. Replaying adds at most one arena of particle generation on affected steps.

The deterministic tests in `liquid-settings.cpp` cover all six faces at negative and positive world coordinates, direct and swept impacts, wall velocity, sliding, two sink types and a 24-step lane crossing. `liquid-solver.cpp` checks the overloaded queue. These are portable reference checks. Game rendering, dynamic body reactions and non-cubic world collision remain outside this comparison.

MSVC C++20 /O2 /fp:strict /W4 /WX passed [liquid-solver.cpp](../tests/liquid-solver.cpp) and [liquid-flow-audio.cpp](../tests/liquid-flow-audio.cpp). Cases include deterministic free flight, the two pressure iterations against a direct double-precision pair calculation, dense emission, fixed step source toggles, true staged audio counts, floor contact, swept collision, lifetime, capacity, sink grouping, removal and shrink. A standalone clang-cl object instantiated the complete client tick and position callback against the pinned 26.60.14 client SDK. No game calls were run.

## dev.37 CPU measurements

The pressure loop now checks kernel overlap against the original grid cell in both iterations, as in v190b. It reuses accepted gradients and artificial pressure only within one iteration. A 262,144-entry bound limits the stored terms. Overflow recomputes neighbors in the same order. Voxel type and expanded-face masks share a 2,048-entry memo with a fresh epoch per 25 ms step. A final stationary sphere exactly tangent to water is excluded by Java's strict distance test. The swept integration check still includes the boundary.

[liquid-collision.cpp](../tests/liquid-collision.cpp) passed 60,000 comparisons against the uncached scanner, together with tangency, floor seam and step invalidation cases. [liquid-cost.cpp](../tests/liquid-cost.cpp) generated 52 particles per step, warmed up to 3,072 live particles and timed 31 steps per scene. Same-session runs used MSVC C++20 /O2 /fp:strict /W4 /WX.

| Scene | Previous median ms | Updated median ms | Updated p90 ms | Previous callback calls per step | Updated calls |
|---|---:|---:|---:|---:|---:|
| Air | 6.544 | 3.715 | 3.940 | 19,634 | 204 |
| Floor | 8.828 | 6.353 | 7.121 | 48,472 | 149 |
| Floor and wall | 14.440 | 8.682 | 9.231 | 42,638 | 165 |

Each row measures one 25 ms step. Two steps run in one native tick. The benchmark uses synthetic voxels and does not include Bedrock world reads, sound, particle submission or rendering. The native adapter has its own block cache, so the callback counts do not measure actual block reads.

## Vector pressure loop and full-budget order

The defaults, clamps, size-dependent coefficients, emission, response and speed limits were checked again against the v190b configuration class, backend and compute shaders. No difference was found.

The pressure loop now tests and evaluates four neighbors at a time with SSE2. It adds results one neighbor at a time in the previous order, without reciprocal estimates or fused operations. Occupied cells are packed in z/y/x order so that x neighbors form one run. [liquid-perf.cpp](../tests/liquid-perf.cpp) matched every particle bit, callback and read count against the previous solver, with /fp:strict. /fp:precise matched as well before the budget fix below. Defining `FPP_LIQUID_SCALAR` selects the portable form, which gives the same result but is slower than the previous scalar loop.

| Scene | Particles | Previous median ms | Updated median ms |
|---|---:|---:|---:|
| Air | 3,072 | 2.753 | 1.963 |
| Floor | 3,072 | 3.877 | 2.430 |
| Floor and wall | 3,072 | 4.569 | 2.831 |
| Dense, size 0.25 | 3,072 | 17.125 | 7.900 |
| Sparse, size 0.025 | 4,096 | 1.649 | 1.604 |

Rows are single 25 ms steps with synthetic voxels. Sparse streams at the minimum size are roughly unchanged.

A full budget is a ring that starts at the write cursor. Compaction after a death used to reset the cursor without unrolling the ring, so new water replaced recent particles. With default settings and lanes alternating between stone and water, 56,829 of 57,349 overwrites were not the oldest particle and some were one step old. The list is now unrolled first and every overwrite takes the oldest. Streams that never fill the budget are unaffected. Particle identities can repeat, as they derive from the slot and emission sequence, so they do not measure age.
