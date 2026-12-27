# Sprint particles

Java 26.4 v190b uses the block 0.2 below the feet, an offset within the runner's width and a spawn height of 0.1. The sprint emitter scales a cube to 0.11–0.17, samples a quarter of the block texture in each dimension and launches at three blocks per second. Each spin component starts between zero and four radians per second.

The Windows client sends all three components to the shared collision simulation. Sprint particles inherit the atlas tint and terrain light. The standard Bedrock emitter remains a fallback when the block renderer is disabled. This fallback only accepts a scalar speed. The strict range check defaults to 96 blocks.

In dev.92 the walking control produced zero sprint ticks. The dev.93 test used scripted movement plus a temporary localized sprint flag. The adapted Bliss 3LR view showed tan chips over oak and gray chips over stone. The world script counted 77 grounded and nine airborne impulse ticks. The client counted 81 spawned, eight airborne skips and zero cap or fallback events over the full session. These intervals include different portions of the movement. Exact tick alignment, per-pixel lighting and suppression of stock particles remain unverified. The movement driver is excluded from the source build.

The portable test covers movement state, range, negative coordinates, 10,000 launch vectors, material, UVs, spin and object limits.
