# Explosion forces and structural collapse

## ID 28

The supplied 26.4 v190b archives match in PhysicsWorld.applyExplosion, executeExplosion and the queued rigid-body lambda, allowing for constant-pool references. MixinClientPacketListener.handleExplosion stores strength 5 and the packet center. Explosion starts with a delay of two. PhysicsUpdater transfers pending events into PhysicsWorld, where updatePhysicsObjects tests delay before decrementing it on each physicsUpdate. DynamicsWorld calls this with its fixed time step of 25 ms. The third such update dispatches the blast.

[BlastQueue](../src/BlockDebrisExplosion.h) models this per-solver delay for a bounded 32 pending events. Clear on level or dimension changes. Enqueue a single position for each explosion, independent of water filtering. Step on the mutable active body span once per fixed physics update. The portable code only changes simulated rigid bodies. Existing liquid spray, ripples, sounds, smoke and block removal are separate.

For bodies within twice the strength, wake and add linear velocity in the normalized direction from the center, biased upward by adding 2 to the normalized Y component and normalizing again. Speed is 15 times the remaining fraction of the radius. The exact boundary wakes a body with zero added speed. Java adds float velocity components, has no terrain shielding and does not multiply by mass. Its center normalization is undefined. We use a finite upward impulse there. The simulation has no disabled kinematic body representation, so only live rows are eligible. Tests cover overlapping blasts, timing, the center and boundary, additive velocity and queue caps.

In the dev.64 local client test, a single stone block was removed above ground and then in a second setup just above water. Five game ticks after each removal, a scripted explosion fired beneath the debris without terrain damage or fire. The dry scene showed stone moving up and outward. The submerged explosion threw fragments above the surface with a visible spray. The client counted two queued and two processed explosions, 75 body responses across the two events and 1,960 spray particles submitted. These checks cover force direction and effect delivery. The formulas and delay were compared to the two Java builds in code. No frame-by-frame trajectory comparison or multiplayer test was performed.

## IDs 29 and 30

Both ServerPhysicsMod implementations agree. The inspected Java server configuration enables collapse and drops, sets maxCollapseObjects to 100 and collapseSpeed to 10. A completed player break starts a chain for its level. There is no placement trigger in that class. FallingBlocks starts at zero ticks, so the next server tick examines neighbors. Later rounds occur on multiples of collapseSpeed. Zero speed runs remaining rounds in the same tick.

[Plan](../src/BlockDebrisCollapse.h) is a read-only portable planner. Create a separate instance per break with the broken cell's integer coordinates. Each server tick, pass step a callable mapping positions to Cell values. Unknown or unloaded cells are treated as supporting and never removed. The return value includes proposed removals with the drop setting, counters and completion status. A shadow set treats previously planned removals as air. There are no hooks, block writes, drops or world installs.

Each frontier point checks 26 neighbors in Y, X, Z loop order. A visited position is not revisited. Air, lava, water, obsidian, bedrock, portals and end portal frames cannot fall. Other blocks qualify only with air, water, lava or cobweb directly beneath. Bedrock aliases include portal, web and flowing liquids. Java calls playerDestroy with the initiating player, current use item and block entity only when drops are enabled, then sets air with updates. It does not spawn a persistent server falling-block entity. Applying these actions in a real world requires owner-approved disposable testing and the appropriate server permission and block-entity handling.

The Java check for too many objects uses strictly greater than the limit after an entire 26-neighbor group. A configured 100 can therefore remove more than 100. Limit::JavaGroup reproduces this for comparison with a separate absolute ceiling of 10,000. Limit::Hard stops at the configured maximum and is the planner default. Each new wave follows the Java set traversal described below. A fresh, read-only test case covers a supported column, an unsupported one, a floating sheet, speed zero and ten, both limit modes, protected blocks and drops. Both standalone tests passed MSVC /W4 /WX /fp:strict. These checks do not establish gameplay parity.


## Collapse order checks

Both supplied v190b builds create a fresh set of positions for each new wave. The order matters because already checked positions are skipped even when their support changes later that round. Minecraft 26.4 uses JOML 1.10.9 and fastutil 8.5.19. The planner maps integer coordinates to their 32-bit Vector3i key and reconstructs the order of a 32-slot open-addressed table. After exceeding 75% fill it doubles the table and re-inserts occupied slots in descending order. The next wave also visits slots in descending order.

[The portable regression](../tests/block-debris-collapse.cpp) compares counts and rolling coordinate checksums after each wave against a separate Java fixture using the two pinned libraries. All 31 rounds matched for a level sheet and two stacks with gaps, including an origin at (−29000273, −32, 28004273). The flat sheet removed 101 candidate cells in five waves with the Java group limit of 100. The hard limit remains exactly 100. This is a read-only test of predicted removals. Block updates, player permissions, actual loot and overlapping player actions need host validation.

## Hosted collapse trial

The optional [host adapter](../src/BlockCollapseHost.cpp) starts the planner after a completed player break leaves air on the server. Client prediction does not start a second chain. It rechecks the affected cell, permissions, loaded chunks, block entities, extra layers and support before each removal. It stops on a failed removal or an invalid owner.

For the dev.67 Creative check, the test area contained a vertical column of four oak planks beside a plank supported by obsidian. After breaking the bottom plank, the other three disappeared one by one. Three plank items were counted in the scene. Both neighboring blocks remained. The host recorded one removal on ticks 0, 10 and 20, spaced 500 ms apart, followed by no removals at tick 30. On this client the liquid query returned an oak plank for the dry cell. The adapter now tests the material for liquid.

This is experimental and disabled without an explicit region. The native mod reads an optional collapse.json from its config directory at startup. It requires enabled, a matching levelId and inclusive min and max arrays of three integer block coordinates in the Overworld. Optional fields are collapseSpeed (10 ticks), maxCollapseObjects (100, Java group counting) and dropBlocks (true). Use disposable worlds only. The feature can permanently remove world blocks. Remove the configuration before loading another test area.

The default basic policy covers oak planks, birch planks, oak logs, dirt, bricks and cobblestone. In dev.68, setting `materials` to `terrain` also admits ordinary vanilla blocks after permission checks. The region remains mandatory. The `dimension` defaults to 0 and accepts 1 and 2. The default `operatorsOnly` setting is true. The adapter skips block entities, containers, waterlogged blocks and unknown materials. It has a cap of 32 concurrent chains. For accepted cells Bedrock computes mining loot using the player and active-use item after successful removal, with automatic destruction drops disabled.

### Hosted rule checks

- Dev.67 broke the centre of an 11 by 11 suspended dirt layer with drops disabled. A separate Java calculation using JOML and fastutil predicted five groups of 8, 16, 24, 32 and 21. The server recorded those groups at ticks 0, 10, 20, 30 and 40. In the world there were 102 empty cells including the player break. The row-major 31-based occupancy checksum matched Java at `22C89D06` and there were no dirt items.
- Dev.68 repeated the centre break in Survival with a diamond shovel and drops enabled over a 3 by 3 dirt layer. The server recorded eight additional removals on tick 0 and no further removals on tick 10. All nine cells were empty and nine dirt items were counted.

These checks cover the tested materials and settings. Other loot tables, exact exhaustion and statistic changes, block entities, plugin protection, overlapping chains and dedicated server behavior remain unverified. No world coordinates or test configuration are bundled.
