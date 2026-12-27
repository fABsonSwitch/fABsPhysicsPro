# Block expiry effects · ID 64

In the supplied Fabric and Forge v190b archives the normalized disassembly matches for `PhysicsRenderable`, `animation.ParticleSpawn`, `ConfigAnimations` and `AdjustableUtil`. The ordinary debris section of `PhysicsWorld.updatePhysicsObjects` agrees through the call to `spawnDeathAnimation(world, true)`. A body crossing zero remaining lifetime emits once. Ragdolls have separate grouping behavior and are outside this adapter.

## Rules

The imported block or parent animation determines the effect. The existing six interpolation curves and three fade modes remain in use. `PhysicsWorld.calculateLifetime` adds a uniform nonnegative float draw times variance to the float lifetime, with the animation speed as the minimum. Native lifetime sampling now uses those float operands. The solver retains double precision fixed steps. The Bedrock renderer interpolates neighboring snapshots, which can smooth very short fades differently from Java.

Each `Particle Spawn` entry rolls once using strict less-than against `Spawn Chance`. Success emits `Amount` particles with independent x, y and z offsets between plus and minus half of `Spread Radius`. The velocity fields pass through unscaled. One optional sound follows at the exact body position, including for an amount of zero. Gain comes from `Sound Volume` and pitch is 0.85 plus a uniform draw times 0.3. Delay uses the listener distance at creation, including the preexisting ten-block threshold. Impact volume controls contact sounds separately.

| Fresh default ID | Effect | Sound | Gain |
| --- | --- | --- | --- |
| 0–2 | Linear shrink, vanish, bounce | None | |
| 3 | 4 lava, 7 poof | Lava extinguish | 0.1 |
| 4 | 6 poof | Fox sniff, approximated by fox ambient | 0.2 |
| 5 | 16 reverse portal | Portal ambient | 0.1 |
| 6 | 16 splash | Dolphin splash | 0.1 |

These rows follow `ConfigAnimations.loadDefaultConfigSettings`. The supplied Fabric profile instead stores lava rows without sound IDs even for several differently named effects. `AdjustableUtil` serializes a missing inverse particle registration as `minecraft:lava` and omits unregistered sounds. Imported entries retain exactly their stored selections. Existing three-animation native files stay unchanged. To try the four additional examples, create a fresh defaults document in a separate directory and copy only the desired animation entries with unique identifiers.

## Native limits and checks

[BlockDebrisEffects.h](../src/BlockDebrisEffects.h) lists supported namespaced particles and sound mappings. Unknown particle names skip their whole row, and unknown sounds stay silent. The raw JSON survives import and export. [The Bedrock adapter](../src/client/BlockDebrisEffectsClient.h) uses legacy particle IDs including Explode for Poof and the active client sound engine. Native sprites, motion, attenuation and sound mixing can differ. No particles are emitted on level reset, terrain read failure, sprint or mining transients. Positions use the final available solver sample. There is no Java global RNG synchronization.

The parser validates Java UI bounds and limits each animation to 256 rows. The timeline accepts up to 2,048 row evaluations, 1,024 particle requests and 32 new sounds per local tick with at most 256 sounds pending. A dimension change or disabled world drops queued playback. The shutdown counters distinguish particle submissions, unsupported particle IDs, budget losses, delayed audio, successful sound handles and unavailable playback. These counts do not prove that an effect was seen or heard.

The focused [test](../tests/block-debris-effects.cpp) exercises a real portable world, inheritance and custom overrides, chance threshold, axis draws, unscaled velocity, pitch, sound-only entries, delayed playback, dimension isolation, reset, cap behavior and invalid JSON. The six offline tests covering these effects, block rules, simulation, contacts, drawing and wind passed strict MSVC compilation. The supplied profile round-tripped all 1,311 block rules and seven animations. A temporary patched client source passed the 26.60.14 syntax check. Live verification should compare one ordinary whole block assigned fresh ID 6 with another assigned ID 3, each at one second lifetime and zero variance, then repeat with spawn chance zero.
