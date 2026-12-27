# Explosion forces and structural collapse

## ID 28

The supplied 26.4 v190b archives match in PhysicsWorld.applyExplosion, executeExplosion and the queued rigid-body lambda, allowing for constant-pool references. MixinClientPacketListener.handleExplosion stores strength 5 and the packet center. Explosion starts with a delay of two. PhysicsUpdater transfers pending events into PhysicsWorld, where updatePhysicsObjects tests delay before decrementing it on each physicsUpdate. DynamicsWorld calls this with its fixed time step of 25 ms. The third such update dispatches the blast.

[BlastQueue](../src/BlockDebrisExplosion.h) models this per-solver delay for a bounded 32 pending events. Clear on level or dimension changes. Enqueue a single position for each explosion, independent of water filtering. Step on the mutable active body span once per fixed physics update. The portable code only changes simulated rigid bodies. Existing liquid spray, ripples, sounds, smoke and block removal are separate.

For bodies within twice the strength, wake and add linear velocity in the normalized direction from the center, biased upward by adding 2 to the normalized Y component and normalizing again. Speed is 15 times the remaining fraction of the radius. The exact boundary wakes a body with zero added speed. Java adds float velocity components, has no terrain shielding and does not multiply by mass. Its center normalization is undefined. We use a finite upward impulse there. The simulation has no disabled kinematic body representation, so only live rows are eligible. Tests cover overlapping blasts, timing, the center and boundary, additive velocity and queue caps.

## IDs 29 and 30

Both ServerPhysicsMod implementations agree. The inspected Java server configuration enables collapse and drops, sets maxCollapseObjects to 100 and collapseSpeed to 10. A completed player break starts a chain for its level. There is no placement trigger in that class. FallingBlocks starts at zero ticks, so the next server tick examines neighbors. Later rounds occur on multiples of collapseSpeed. Zero speed runs remaining rounds in the same tick.

[Plan](../src/BlockDebrisCollapse.h) is a read-only portable planner. Create a separate instance per break with the broken cell's integer coordinates. Each server tick, pass step a callable mapping positions to Cell values. Unknown or unloaded cells are treated as supporting and never removed. The return value includes proposed removals with the drop setting, counters and completion status. A shadow set treats previously planned removals as air. There are no hooks, block writes, drops or world installs.

Each frontier point checks 26 neighbors in Y, X, Z loop order. A visited position is not revisited. Air, lava, water, obsidian, bedrock, portals and end portal frames cannot fall. Other blocks qualify only with air, water, lava or cobweb directly beneath. Bedrock aliases include portal, web and flowing liquids. Java calls playerDestroy with the initiating player, current use item and block entity only when drops are enabled, then sets air with updates. It does not spawn a persistent server falling-block entity. Applying these actions in a real world requires owner-approved disposable testing and the appropriate server permission and block-entity handling.

The Java check for too many objects uses strictly greater than the limit after an entire 26-neighbor group. A configured 100 can therefore remove more than 100. Limit::JavaGroup reproduces this for comparison with a separate absolute ceiling of 10,000. Limit::Hard stops at the configured maximum and is the planner default. Each new wave follows the Java set traversal described below. A fresh, read-only test case covers a supported column, an unsupported one, a floating sheet, speed zero and ten, both limit modes, protected blocks and drops. Both standalone tests passed MSVC /W4 /WX /fp:strict. These checks do not establish gameplay parity.


## Collapse order checks

Both supplied v190b builds create a fresh set of positions for each new wave. The order matters because already checked positions are skipped even when their support changes later that round. Minecraft 26.4 uses JOML 1.10.9 and fastutil 8.5.19. The planner maps integer coordinates to their 32-bit Vector3i key and reconstructs the order of a 32-slot open-addressed table. After exceeding 75% fill it doubles the table and re-inserts occupied slots in descending order. The next wave also visits slots in descending order.

[The portable regression](../tests/block-debris-collapse.cpp) compares counts and rolling coordinate checksums after each wave against a separate Java fixture using the two pinned libraries. All 31 rounds matched for a level sheet and two stacks with gaps, including an origin at (−29000273, −32, 28004273). The flat sheet removed 101 candidate cells in five waves with the Java group limit of 100. The hard limit remains exactly 100. This is a read-only test of predicted removals. Block updates, player permissions, actual loot and overlapping player actions need host validation.
