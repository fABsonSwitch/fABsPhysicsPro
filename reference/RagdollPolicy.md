# IDs 33–34 · Death policy

[Policy](../src/RagdollPolicy.h) · [Standalone tests](../tests/ragdoll-policy.cpp) · [Rig](RagdollRig.md) · [Dynamics](RagdollDynamics.md)

## Evidence

Compared the supplied v190b Fabric and Forge 26.4 archives. The `PhysicsMod`, `PhysicsRenderable`, `PhysicsEntity`, `MobSetting`, `BreakableRagdoll`, `MainRenderer`, `ConfigAnimations` and `ContactSimulationCallback` class files matched byte for byte. The `PhysicsWorld` files differ, but normalized instruction listings of `calculateLifetime`, both relevant `addBlockParticle` overloads and `updatePhysicsObjects` matched. Checked both `ConfigClient` initializers and the local Fabric profile. The JARs were inspected without running them.

## Selection and capture

`MixinLivingEntity.onDeath` dispatches on the client render thread for an enabled type. `PhysicsMod.blockifyEntity` skips invisible entities and repeated non-player IDs. A missing Java rig mapping falls back to separate cuboids. The Bedrock bridge retains the ordinary death effect when no suitable capture is available. It does not remove a server actor.

`policy::resolve(enabled, main, mobRule)` returns an optional pair of settings and animation. Java mode ordinals are 0 articulated, 1 blocky, 2 fractured, 3 fractured with blood, 4 off, 5 inherit, 6 breakable, 7 breakable with blood. Only 0, 6 and 7 after resolution enter this solver. A mob override inherits each field independently. The sentinels are type 5, lifetime 100, variance 30 and a missing animation. Defaults are mode 0, lifetime 4 s, variance 3 s, joint break force 1, joint blood 1 and limit 16. The local profile has no customized mob entries.

## Placement and velocity

- `PhysicsMod.createParticlesFromCuboids` uses the submitted pose times the inverse local pivot transform. It adds the interpolation of old and current entity position using the partial tick. The captured arithmetic vertex mean becomes the mesh offset. `PhysicsWorld.addBlockParticle` subtracts the physics-world origin for numerical precision and translates by that mesh offset. World-space drawing restores the origin. There is no extra vertical launch offset.
- For already posed actor-relative vertices, pass `model.seeds(*origin(previous, current, partial))` after checking the optional result. If capture already supplies the interpolated world origin, pass it directly. Include any residual pose translation exactly once. The mesh bridge already adds each part's mean.
- `PhysicsMod.blockifyEntity` uses the current mob position to query the nearest non-spectating player at squared distance **strictly below 64**. Java's boolean argument is false, so creative players qualify. The push is five times the normalized vector from the player to the mob after replacing its Y component with 2. The mob's own movement in blocks per tick is multiplied by 10 and added whether a player was found or not.
- Call `launchVelocity(mob, deltaPerTick, nearestNonSpectator)`, then `applyLaunch(model.rig(), seeds, *velocity, randomUnit)`. `randomUnit` returns a float in [0,1). `BreakableRagdoll.add` only overrides motion when double-precision squared speed exceeds 0.01. A qualifying launch assigns the same float linear velocity to every dynamic body and three independent angular components of `(u - 0.5f) * 10.f`. An invalid draw fails before assigning any velocities. Fixed attachments consume no launch draws. The Java random stream itself is not reproduced.

## Lifetime and visuals

`BreakableRagdoll.add` shares the first viable root's lifetime across all linked bodies. Use the existing `sampleLifetime(settings, unitFloat, animation.speed)` once. The result is at least the despawn duration. `tick(remaining, simulatedSeconds)` reproduces double subtraction followed by float storage. Skip frozen bodies. `expired` is strict below zero for a ragdoll. Java waits until all linked bodies have expired before removing the object. A shared timer assumes they advance together.

`PhysicsRenderable.isDespawning` includes equality with animation speed. The Java world counts active ordinary rigs outside the despawn phase, excluding kinematic and dynamic special rigs. When over the limit it walks from the list head, skips dynamic rigs and clamps each selected rig's linked timers to at most the animation speed. A rig already shrinking at the head can consume an iteration. Use `startDespawn` for the clamp. Queue ownership and scheduling stay with the caller.

`appearance(remaining, animation)` follows the default linear curve, with speed 0.5 seconds and type Shrink. Another overload accepts a curve callable on the remaining fraction. Type 0 scales geometry, 1 changes alpha only, 2 does both. `MainRenderer.queueDrawCall` scales the body transform before drawing its meshes. Apply that scale around the interpolated dynamic center to all attached vertices, including the offset of each overlay. Keep collision extents unchanged. The separate fire-burn path, non-linear preset curves, death particle definitions and other custom animation assets are outside this helper.

## Breakage

The standard mode passes a negative threshold. Both break modes set equal force and torque limits on the Java D6 joint only for a positive configured value. The portable solver estimates those reactions. `ContactSimulationCallback.onConstraintBreak` takes the joint's first actor-local anchor to world space. A mob in mode 7 with positive joint blood requests `int((8 + randomInt(12)) * jointBlood)` particles at that point. Use `breakCount(settings, roll12)` once per actual separation event with an integer 0 through 11. Rendering and any local effect budget are separate.

Standalone MSVC C++20 /O2 /W4 /WX /fp:strict checks passed for placement, nearest distance, vertical push, quiet and active launches, invalid random draws, inheritance, shared lifetime, animation boundaries and break counts. No client, visual or multiplayer check was performed.
