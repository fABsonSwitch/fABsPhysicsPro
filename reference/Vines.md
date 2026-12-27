# 49 · Vines and hanging plants

## Reference

The supplied Fabric and Forge v190b 26.4 archives contain matching class bytes for ConfigVines, VineSetting, DynamicSetting, VineHelper, VineRagdoll, DynamicRagdoll, IRigidBody and MixinClientChunkManager. ConfigVines.loadDefaultConfigSettings agrees with the Fabric profile's physics_vines_client_config.json for these entries.

| Family | Fixed end | Drive stiffness / damping | Gravity | Side recheck |
| --- | --- | --- | --- | --- |
| vine | top | 45 / 45 | yes | yes |
| cave_vines, cave_vines_plant | top | 45 / 45 | yes | no |
| weeping_vines, weeping_vines_plant | top | 45 / 45 | yes | no |
| pale_hanging_moss | top | 45 / 45 | yes | no |
| twisting_vines, twisting_vines_plant | bottom | 2400 / 10 | no | no |

All five default to linked physics with unit hitbox scales. The twisting flag named alwaysInWater disables gravity in VineRagdoll.updatePhysics. It does not force a wet sample.

- MixinClientChunkManager.searchConnections walks upward. VineHelper.initFromConfigSettings supplies reverse partner mappings. DynamicSetting.createPart uses block-local mesh means. The rigid body uses model extents with unit cube fallback for planar geometry. The kinematic hook sits above or below the first center by 1 minus the fractional local Y. Original interior joints use the lower block's horizontal offset at its top. New growth uses the existing tip's horizontal offset.
- VineRagdoll.createJoint uses identity orientation and zero target speed, acceleration drives on swing and twist with force limit 100000 and an explicit soft X twist limit of ±0.3926991 radians with spring 60 / 10. No explicit swing cone or break torque was found. The attached root skips terrain collision.
- VineRagdoll.blockUpdate releases the changed cell and the tipward side as one linked object. Gravity returns, the first moved body (next toward the tip if present) receives independent velocity components (u − 0.5) × 9 and the chain gets one lifetime max(0.5, 4 + 3u) seconds by default. Disabled linked physics gives it zero lifetime. Ordinary vine side connection requests block rechecks after release.

## Client integration

1. Gate loaded chunks with `vines::inRange(playerBlock, chunkX, chunkZ, settings)`. VineHelper.isChunkInRange compares horizontal squared distance to chunk center with a strict 32-block default. Classify vanilla IDs and collect contiguous columns bottom to top using `follows`. Treat unloaded neighbors as unknown. Supply each Block's local vertex mean, axis-aligned extents and caller-owned model key. Capture the actual textured block mesh, preserving cutout faces, state, light and tint.
2. Call `Chain::initialize(blocks)`. Index zero is now the fixed end. Use `bounds()` for a Candidate and `vines::select` on loaded attached chains. PhysicsWorld.freezeUpdate budgets the nearest 20 dynamic block objects by default across types. Freeze the rest with `setFrozen(true)` and retain vanilla drawing when no replacement is available. Initialization here starts active, so gate on loaded state before stepping.
3. Call `advance(seconds, scene)` once per client update. Supply `bool scene.visit(Box area, emit)` for terrain boxes, ragdoll planes and optional MovingBox actor proxies with blocks/second velocity. Exclude the vine's own geometry. Optional `scene.wind(Vec)` returns sheltered Wind with physical strength and `scene.fluid(Vec)` returns debris::Fluid. Failed terrain reads leave the current substep unpublished. Use `block(i)->model`, `worldPoint(i, localVertex, partial)`, `pose(i, partial)->rotation` for normals and `appearance().alpha`. World points include final shrink. Drop expired objects.
4. Call `extend(block)` at the free tip or `refresh(block)` for same-family geometry changes. A refresh preserves the original pivot. Use `attached.detach(changedCell, emptyChain, {lifeRoll,{xRoll,yRoll,zRoll}}, settings)` with independent unit samples. Queue client-only rescans for fallen indices with `recheck(i)`, in descending Y order. Retire empty chains. No world writes are needed.

## Scope and checks

This portable approximation uses the existing oriented-box contact and impulse solver, 25 ms steps, 24 constraint passes, and an anchor correction on unobstructed attached chains. It bounds work at 256 blocks per chain, 250 ms per call and 128 obstacles / 64 contacts per segment per step. It does not reproduce PhysX exactly. No self-collision, two-way actor response, automatic chunk scans, native rendering or config reader is included. Classification deliberately limits joins to the same normalized family. Java also permits custom partner and chain/lantern rules outside this scope. Bedrock berry aliases and actual model geometry need client validation.

Standalone tests/vines.cpp passed MSVC C++20 /W4 /WX /fp:strict /O2. Cases include all five families, chunk edges, nearest-object budget, transformed pivots, planar fallback, growth, model refresh, frozen and unavailable terrain, contact limits, 256-block maximum, moving actors, wind decay, ground and water, release direction, lifetime and cleanup. Client behavior remains unverified.
