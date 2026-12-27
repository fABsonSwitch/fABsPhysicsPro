# Item breakage and consumption, ID 39

## Java evidence

The supplied Physics Mod Pro v190b Fabric and Forge 26.4 archives have identical class bytes for `MixinLivingEntity`, `MixinItemRenderer`, `ParticleSpawner` and `PhysicsMod`. The installed 26.4 Java client provides the vanilla callbacks. The mod defaults and the supplied Fabric profile enable both effects, with 96-block range, particle lifetime 0.1 seconds and variance 3 seconds.

* `ItemStack.onUseTick` and `Consumable.shouldEmitParticlesAndSounds` request five ordinary particles if elapsed ticks exceed the integer part of total ticks × 0.21875 and the positive remaining tick count is divisible by four. `LivingEntity.updateUsingItem` does this before decrement. `Consumable.onConsume` requests 16 once. Both require consume particles. An uninterrupted 32-tick use produces 46 ordinary particles.
* `MixinLivingEntity.spawnItemParticles` replaces that generic call in a client level with an initialized camera when eating physics is enabled and the actor eye is strictly within range of the camera. It doubles the count, yielding 92 cubes in the example. This also applies to the five particles from vanilla `LivingEntity.breakItem`.
* `MixinLivingEntity.handleEntityEvent` adds a separate shatter for a nonempty breaking stack in the local player's first-person main or off hand, gated by item break physics. The Java events are 47 and 48. The mixin leaves the original event, sound and generic particle path intact. This shatter has no camera-distance gate.
* `PhysicsMod.renderHand`, `PhysicsMod.renderItem` and `MixinItemRenderer.physicsmod$grabItemBreakTransformation` supply the submitted hand pose with camera translation, swing and bobbing. `PhysicsMod.blockifyItemStack` reads the GROUND particle material independently. Both frame dimensions must be ≤32. It visits columns then rows and skips only frame-zero texels with zero alpha. Each remaining center (u,v) spawns a body at transformed (u,1−v,0.5), with width and height about 2/(3 × sprite width) and depth about 1/24 before scaling. Each velocity component ranges from −1 to 1, with Y multiplied by 1.6.
* `ParticleSpawner.spawnEatingPhysicsParticle` uses a cube side in [0.04,0.10) and a single texture point with each coordinate in [0,0.75). Mouth position and velocity use negative pitch followed by negative yaw. Velocity is multiplied by 15, then Y is scaled by 1.3 and increased by 1. Both effects use angular components in [0,4), Java group 16, mask 19 and default lifetime max(0.5, 0.1 + 3 × uniform) with shrink over the final 0.5 seconds.

## Portable adapter

Use one `physics_pro::item_fragments::Burst` per accepted effect. `eat(Bite, Atlas, unit, settings)` accepts the original source count from `useCount`, `completionCount` or `breakCount`. `shatter(Broken, Atlas, unit, settings)` accepts a world-space hand pose and row-major alpha span. The zero-argument callback returns independent values in [0,1). Failed admission preserves the previous effect. Keep stock particles when an effect cannot be admitted. Replace only the generic particle call once the native event and draw path are verified.

Advance with `advance(.05, scene, dimension)`, draw with `draw(partial, emit)`, and retire on `expired()`. The callback takes a mesh triangle, white tint and opacity. Each face is an ordered ABC, ACD pair with identical UVs on every corner. A fallback can use the texture point from an identity Atlas, floor each component times its frame dimension, and apply the corresponding packed color to white geometry. In the generic path the random point may itself be transparent.

Each effect admits at most 1,024 cubes, with no partial admission. The portable solver pages independent bodies, omits mutual collisions and retires the whole burst on unavailable terrain. Group and mask are metadata. The hand transform handles rotation and scale without shear. Random draws reproduce distributions only. The tests exercise counts, pose, range, independent toggles, transparent and partially covered pixels, UVs, lifetime, interpolation, 32² bodies and missing terrain on the second page.

## Optional local sprite table

Run `python -B tools/export_item_masks.py <26.4-game.jar> <new-private.json>`. Keep the derived table local. It contains game colors and must stay out of source, packages and uploads. The JSON format is `fABsPhysicsPro/item-masks-v1`. Under `masks`, each namespaced item maps to `width`, `height`, `alpha` and `rgb`. Arrays use row-major order from the upper left. Alpha bytes are 0–255. Colors are integers 0xRRGGBB before tints or lighting.

The exporter reuses the depth tool's ownerless GROUND selector, follows inherited particle references and the generated model's layer0 default. Java `ItemStackRenderState.pickParticleMaterial` chooses a random active layer. The exporter omits unequal possible textures, unknown models, fully transparent frames, unsupported PNGs and oversized frames. Animated textures use the physical top-left frame, following `SpriteContents.isTransparent(0,x,y)`. This table does not apply runtime pack overrides or component-specific tinting.

The local 26.4 JAR resolved 1,582 of 1,686 definitions. Apple, bread and wooden pickaxe each measured 16×16 with 114, 138 and 68 visible pixels respectively. An independent System.Drawing decode matched visible counts and position-weighted RGB sums. Run `tests/test_item_masks.py` with optional environment variable `FPP_GAME_26_4` pointing to the game JAR for the real-input regression.

## Windows client

Place the local output at `mods/fABsPhysicsPro/config/item-masks.json`. An absent file keeps the original effects. The renderer uses white geometry with per-pixel sprite color. Custom pack tints and animated frames can differ.

The client reads the remaining duration while food is in use and observes `Player::eat` for completion. A successful `hurtAndBreak` can represent ordinary wear. Only the empty stack triggers the additional bursts. Predicted and host notifications for the same action are coalesced. The item pose comes from the most recent first-person hand pass.

In dev.90 the isolated host ran a 32-tick apple use with simulated hold. Six bites and one completion produced visible red fragments. One ordinary mining hit kept the pickaxe. Two exhausted pickaxes were removed and produced two shatters. The count was 248 particles (92 + 2 × 78), 309 submitted frames and zero rejected draws. The temporary hold and wear instrumentation is excluded from production. Exact first-frame alignment, stock particle overlap, offhand breaks and a separate multiplayer client remain unverified.
