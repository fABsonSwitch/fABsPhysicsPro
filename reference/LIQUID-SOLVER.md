# IDs 55–57 · Portable liquid simulation

Both supplied 26.4 v190b archives have matching SHA-256 across all 18 liquid compute shader entries. The CPU implementation uses original C++ and does not bundle them. This is a separate simulation from ocean waves and ordinary water blocks.

## Client integration

Own one [liquid::ClientSimulation](../src/client/LiquidSimulation.h) on the client level thread. Call once per unpaused 20 Hz level tick. Feed a real use-button state and UI gate. The helper reads the local player's held items and vanilla block hit. It never consumes the action, places a block or installs a hook.

```cpp
auto stats = simulation.tick(player, useDown, screenOpen, volume,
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
- Bedrock's adapter uses material-based full voxel occupancy. Partial block boxes, oriented dynamic colliders, rigid-body impulses, worker dispatch, compute-grid compaction order, shader rendering and Java's interior render thinning remain outside this implementation. CPU particle ordering can differ from GPU atomic scatter. The adapter outputs all live instances. It needs a caller-owned renderer.
- The inspected profile requests 5,242,880 particles, with a Java backend maximum of 4,194,304. The portable solver's default is 4,096. The native adapter selects 1,024 for a lower test cost. It overwrites particles when full, shortening effective visible lifetime during sustained flow. Staging stays limited to 131,072 requests per step. The CPU path compacts dead entries immediately.

## Tests

MSVC C++20 /O2 /fp:strict /W4 /WX passed [liquid-solver.cpp](../tests/liquid-solver.cpp) and [liquid-flow-audio.cpp](../tests/liquid-flow-audio.cpp). Cases include deterministic free flight, the two pressure iterations against a direct double-precision pair calculation, dense emission, fixed step source toggles, true staged audio counts, floor contact, swept collision, lifetime, capacity, sink grouping, removal and shrink. A standalone clang-cl object instantiated the complete client tick and position callback against the pinned 26.60.14 client SDK. No game calls were run.

The latest local free-flight benchmark generated 52 particles per step and averaged six steps at capacity. CPU cost per 25 ms step was 1.39 ms at 512, 2.72 ms at 1,024, 4.61 ms at 2,048 and 8.29 ms at 4,096. These numbers exclude SDK world access, contacts with complex terrain, sound and rendering. Test with an isolated client before choosing a larger budget.
