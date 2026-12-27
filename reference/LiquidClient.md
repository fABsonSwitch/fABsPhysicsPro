# Liquid source acquisition and client motion

The current runtime already owns input, two 25 ms CPU solver steps per client tick, audio, contact ripples, resource pack drops and the optional Bliss surface marker pass. This change feeds those paths. It does not add GPU simulation, new shaders or a second renderer.

## Reference

The supplied Fabric and Forge v190b 26.4 archives contain byte-identical LiquidSourceInput and compute/LiquidVoxelWorldBridge classes under net.diebuddies.physics.liquid. Their SHA-256 prefixes are CE06AD5512774396 and CB573E5736A83FE5, respectively.

- LiquidSourceInput.pollClientInput detects the mapped use transition while a level is active and no screen is open. The handler requires effective crouch and a stick in either hand. It accepts a supplied block hit, falls back to the current hit when absent, and first checks the adjacent source, then the clicked source. An air ray can remove a source within six blocks. Existing Sources handles those priorities.
- LiquidVoxelWorldBridge tests the water fluid state before solid shape handling. A water cell is a sink when at least one of its six neighbors lacks water. The Bedrock adapter checks the primary material and the liquid layer for non-air blocks, including waterlogged solids. Dry block collision still uses the existing coarse material test.

## Wiring


ClientUse keeps the original LiquidUse latch. GameMode startBuildBlock and optional first-event useItemOn supply copied cells and faces. The original use action always runs. Native callbacks are scoped to the current local player and dimension. The mouse callback still records only button transitions. The matching useItemOn lane takes priority over startBuildBlock. A mismatched count or overflow falls back to the current level pick when no complete lane exists. Air requests use the current eye and view. There is no per-click timestamp correlation. Matching counts assume ordered delivery within a tick. Menu, owner, dimension and reset boundaries discard queued targets. Stick and crouch must still be active at consumption. Captured target counts measure candidate samples, including held actions, independently of accepted toggles.

TickTrail captures the first half-step and joins a surviving particle's motion across both solver steps for the 50 ms RP and Bliss carriers. It requires matching identity and exact shared world position. A reused identity with ambiguous endpoints, a long hash chain, more than 4,096 particles, travel over 1.2 blocks, or midpoint deviation greater than half the visible radius retains the final solver segment. This is a Bedrock interpolation choice. The 25 ms solver, contact timing and shader budget remain unchanged.

## Checks

The liquid-client, liquid-use, liquid-solver, liquid-collision, liquid-surface and liquid-flow-audio tests passed under MSVC C++20 /W4 /WX /fp:strict. Coverage includes changed aim, all six faces, duplicate native paths, two distinct clicks, ambiguous batches, world and menu boundaries, wet cells, a real two-step solver particle at large coordinates, ID collisions and abrupt turns. A reordered synthetic stream matched all 3,072 particles and sent 1,024 full-tick markers via SurfaceFilter. The patched runtime passed a syntax-only clang-cl /Zs check against the pinned 26.60.14 client SDK using temporary source copies.

On Bedrock 26.60.14 with the Bliss surface pass enabled, four crouched stick clicks toggled one source on, off, on and off. All four captured targets were accepted with no duplicates or ambiguous ticks. The client showed refracted highlights on the source block and floor. Additional checks remain open. Try a quick crouched stick tap followed immediately by a camera turn. Confirm the original face emits, holding does not retoggle, two distinct taps preserve their targets when both callbacks arrive, and a menu click has no effect. Compare captured targets, ambiguous ticks, hook status and accepted actions on level exit. Test waterlogged blocks versus dry blocks. Inspect a falling stream with and without the supported Bliss export for gaps and for streaks through sharp deflections.
