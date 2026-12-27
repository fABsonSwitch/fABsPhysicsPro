# Leashes and fishing lines, IDs 47–48

## Java evidence

The supplied v190b Fabric and Forge 26.4 archives have identical LeashConstraint, FishingHookConstraint, MixinFishingHookRenderer and RenderConstraint bytes. MixinMobRenderer differs at class level. Its inspected simulation and leash submission methods agree between loaders. ConfigClient defaults match the supplied profile. ClothSettingsScreen offers both lengths from 0.1 to 30 in increments of 0.1.

| Setting or behavior | Leash | Fishing line |
|---|---:|---:|
| Enabled | leashPhysics = true | fishingRodPhysics = true |
| Configured length | leashLength = 3 | fishingLineLength = 12 |
| Points / segments | 20 / 19 | 48 / 47 |
| Rest length per segment | 0.15 | 0.25 |
| Rest length summed | 2.85 | 11.75 |
| Tube radius | 0.035 | 0.02 |
| Upward world contact weight | 0.25 | 0 |
| Maximum emitted triangles | 200 | 480 |

Java initializes point i using the float fraction (i − 1)/pointCount. Each stick uses configured length divided by pointCount. At each tick the two locked endpoints move directly to the captured start and end, while unlocked points retain 0.855 of their previous displacement and receive gravity plus 42 times horizontal wind strength and direction times elapsed seconds squared. Movement is divided across 20 ordered midpoint-projection iterations. A locked endpoint keeps its position while the free end takes its half of the correction. Coincident points use the reference +Z half-length offset. There is no extra noisy banner wind field.

WorldConstraint inspects the previous point bounds. If any floored axis spans more than 15 blocks, world contacts are skipped that tick. Otherwise Java gathers a one-block halo, using fence visual shapes and ordinary collision shapes, ignoring air and configured vines. It tests the first containing box with 0.05 padding and weights the top distance by the value in the table. The zero fishing weight selects the top face. The adapter accepts nearby world-space boxes in caller order. It does not query the world or recreate the Java spatial map.

## Portable interface

Include `Rope.h` and use `physics_pro::rope`. For each visual line, retain an independent `Line`. MixinMobRenderer supports more than one leash state per actor. Key by owner, target and pin index. For fishing use a player and hook identity. Clear on actual removal, stop, dimension change or endpoint replacement. Reinitialize on settings changes. Avoid using these visual rest lengths to change movement, despawn, catches or pulling.

1. Use `leashEndpoints({start,end},water)` for native leash pins, or `fishingEndpoints(hand,hookOld,hook,partial,water)`. The latter interpolates the hook and adds 0.25 to Y. `OceanOffsets` holds the already interpolated source and target vertical corrections. Supply zeros if positions already include ocean offsets. The Java stock fallback also adds source minus hook Y corrections to the fishing line origin offset and adjusts both standard leash pins independently.
2. Prefer a measured native hand attachment. `fishingHand(FishingView)` implements the 26.4 FishingHookRenderer fallback. The arm follows the main arm if it holds the rod, or the opposite otherwise. Third person uses interpolated body yaw, scaled 0.35 lateral and 0.8 forward offsets and a 0.45 scaled drop with another 0.1875 when crouching. First person is local only and uses an orthonormal forward/left/up camera basis, aspect, near plane and option FOV, then the vanilla swing rotations. Pass an interpolated eye position for either mode. All endpoint helpers operate in world blocks.
3. Call `line.initialize(Kind::Leash,ends,settings)` or `Kind::Fishing` on admission. Check `settings.enabled(kind)` every frame. A failed new initialization preserves the old line. Clear it explicitly if no longer wanted. `queryBounds()` exposes the optional scan box with an exclusive upper limit. Pass an `Environment` to `step(ends,env)` once per client tick with elapsed seconds, dimension gravity, wind at the first point and up to 8,192 nearby shape boxes. Storage is fixed at 48 points with no heap allocations in the solver.
4. Call `draw(partial,currentEndpoints,emit,whiteTextureIndex)` each visible frame. RenderConstraint repins the two ends to their current positions independently of the interior interpolation. The callback receives a mesh triangle, normalized RGB and opacity. Use the arbitrary triangle path and white texture. Java emits capped, pentagonal tubes using the outgoing tangent, world up and reverse circular traversal. The first vertex of each triangle selects color. Leads alternate two browns, fishing line is opaque black. UV is fixed at (0.01, 0.99). Java uses the source block and sky light for a lead, and hook light for a fishing line. Lighting is a native responsibility. The portable helper preserves a perpendicular frame on perfectly vertical spans and skips collapsed triangles. These degenerate cases can produce fewer triangles than the maximum.

## Pinned Bedrock 26.60.14 integration leads

* `DataDrivenRendererV2::generateFrame` is MCAPI and already observed by the project. Its `mLeashedActors` and requested actors are candidates for visibility. Check the collection's timing before and after the original frame. `Actor::isLeashed()` and `Actor::getLeashHolder()` are MCAPI. The level's virtual `fetchEntity(id,false)` can resolve a holder, including a knot.
* `Actor::mLeashRopeSystem` points to a RopeSystem with `mRenderMutex` and `mRopes`. Each Rope has `mParameters` with start/end pins, `mIntermediateData` with previous/current pins, and `mRenderPoints` with old positions and moves to new positions. These are diagnostic leads. Confirm the correct owner thread, synchronization, endpoint order and coordinate space before relying on them. Prefer copied render snapshots with no writes, raw references or blocking of the render thread. `ActorRenderer::getLeashOffsets` is virtual. The direct `$renderLeash`, `_getLeashPins` and static submission helpers are MCNAPI and the internal LeashPins layout is opaque.
* FishingHook exposes MCAPI `postNormalTick` as a possible client observation point. Confirm world and owner via `Actor::getOwner()`, owner hook identity via `mFishingHookID` and current position via `Actor::getInterpolatedPosition`. `Actor::getAttachPos` accepts WeaponAttachPoint or Eyes. The SDK exposes ItemInHandRenderer's fishing-line material but no verified dedicated line-only suppression hook. `Actor::fetchFishingHook` is MCNAPI. Do not cancel the owner, bobber or held item, call retrieve, or change either gameplay actor.
* Java cancels ordinary submission when the option is on. A native replacement should retain stock until a scoped submission and successful draw are both verified. Neither line has a reference-specific 48-block activation gate. The observed logic follows the native visibility and owner state.

## Offline verification

Standalone C++20 MSVC /O2 /W4 /WX /fp:strict passed `tests/rope.cpp`. Checks include both default lengths, bounds, moving pins, collision direction, disabled modes, first/third person arm poses, ocean offsets, vertical and coincident lines, tube shading, cleanup and 1,000 moving ticks. Both midpoint trajectories matched an independent scalar reconstruction at ticks 1, 5 and 30. One isolated 48-point run measured 14.91 microseconds per tick in air, excluding rendering and world collection. These checks do not cover the renderer.

## Local Bedrock checks

On 26.60.14 the lead renderer reads the native rope under a nonblocking lock and resamples the line at the available render points. A tethered cow showed one lead across three distances. The test recorded 564 updates and 1,458 contacts. Other lengths and remote holders remain unverified.

For fishing, the local hook supplies the moving endpoint. The client adjusts intermediate positions on a matching 17-point line strip. It preserves the native endpoints and skips candidates that fail the span or layout checks. In dev.109 a cast on snow started at the saved 5.5-block length. Resetting Cloth changed the line to 12 while cast and reeling removed it. The run recorded 1,203 ticks and 3,864 matches from 3,870 candidate strips. Exact Java shading, unrelated custom line renderers and remote fishing remain unverified.
