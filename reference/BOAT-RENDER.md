# Boat rendering · ID 04

[BoatRender.h](../src/client/BoatRender.h) and [BoatRender.cpp](../src/client/BoatRender.cpp) add an optional client draw adapter. The client registers tilt for the matching tick-clock export. Legacy exports and unrelated packs keep the normal draw path.

## What the two Java archives do

SHA-256 matched across the user-supplied 26.4 v190b Fabric and Forge class entries for MixinEntity, MixinEntityRenderDispatcher and OceanRenderState. The 219 nonblank disassembly lines for OceanWorld.extractEntityOffset also matched in order after normalizing constant-pool indexes. MixinBoat differs in loader-specific splash spawning.

- MixinEntity updates vertical offset and tilt at the end of an entity tick. It samples the boat center and points one horizontal view-vector step forward, backward, right and left. Roll targets atan2(left − right, 2) and pitch targets atan2(stern − bow, 2). The view vector's horizontal components include the cosine of pitch.
- The vertical spring scales the displacement error up to a half-block threshold, accelerates upward by 0.241 or downward by 0.041, and damps by 0.6 or 0.95 respectively. A pre-step offset more than 0.075 blocks above the target marks loss of contact. While airborne, angular velocity decays without following a new target. While grounded it adds 0.2 times the angle error then damps by 0.6. Both angular paths include a cubic limiting factor at 130 degrees. Sticky mode overrides the result and clears airborne state.
- MixinEntityRenderDispatcher extracts the render state with a partial tick. OceanRenderState applies vertical heave first. For a boat the rotation pivot lies 0.375 blocks above its draw origin. The angle defining the horizontal forward axis is −radians(yawDegrees − float(π)). The unusual subtraction is in the bytecode before degree conversion. Forward X and Z are sine and cosine of that angle. The pose stack receives negative roll around forward, then positive pitch around the right axis (forward Z, 0, −forward X). The final translation cancels the pivot.
- A rider has a separate pivot difference and relative yaw path. The Java culling box, camera alignment and block ray are separate operations. See [Waterline](WATERLINE.md).

## Existing native data path

[Splashes.cpp](../src/client/Splashes.cpp) collects eligible wet boats on client level ticks. It includes BoatRideable and ChestBoatRideable and can separately collect registered custom boats. [BoatWater.h](../src/BoatWater.h) computes heave and tilt, publishes previous/current frames and drops unseen IDs. [BoatPoseApi.cpp](../src/client/BoatPoseApi.cpp) sorts snapshots and reads under a mutex. The exported v1 read interpolates height, roll and pitch at the requested alpha. Velocity and airborne status use the latest tick. The renderer reads a value copy and releases the API locks before invoking the original draw.

The standard spring and tilt formulas agree with the traced boat path. Remaining differences include the native wet and immersion filters, missing columns or a depleted sampling budget, per-boat layer selection, and no sticky override in BoatWater. A missing snapshot leaves the original draw untouched. A newly acquired snapshot may start from a zero previous pose. The selected pack's clock, anchor and masks must match the CPU samples to put the boat on a particular visible wave. The pose API previously had no draw consumer in the project.

## Pinned client route

BoatRenderer and ChestBoatRenderer are empty SDK declarations. The SDK marks the explicit-position overload of ActorRenderDispatcher::render as MCAPI. Its arguments are BaseActorRenderContext&, Actor&, camera target Vec3 const&, draw position Vec3 const&, rotation Vec2 const& and the lighting flag. The adapter intercepts only this overload. It calls the original exactly once. It recognizes the two native boat types, skips non-world and map contexts, and reads the matching runtime ID at mFrameAlpha. No actor pointer survives the invocation.

| Mode | Effect |
| --- | --- |
| Observe | Count both types and successful pose reads, inspect matching pivots and stack state, forward original arguments. |
| Heave | Pass a private draw-position copy with the sampled offset added on Y. Leave rotation and lighting inputs unchanged. |
| Tilt | Start with heave. Require an exact matching origin and an identity world-matrix stack. If all three target components are NaN, require camera-relative coordinates. Otherwise keep heave only. |

Tilt uses MatrixStack::push(false) and the SDK's scoped MatrixStackRef destructor. The temporary top receives the two GLM rotations about the **already shifted** pivot, preserving the order of Java's vertical translation. This input validation checks a coordinate convention. It cannot prove a particular backend consumes the world matrix. The scene camera, actor coordinates, client collision and dedicated server state are unchanged. Passenger and custom-boat transforms are outside this adapter. The separate renderWaterHole entry is MCNAPI. The water plane may still enter a hull.

## Integration and QA

Include client/BoatRender.h in the client lifecycle and enable the boat registry before enabling observation. Call enableBoatRender(BoatRenderMode::Observe) first. Call enableBoatRender again with Heave or Tilt to change mode without duplicating registration. Call disableBoatRender() before clearing effects and the boat registry. A false return defers unloading until a successful retry.

boatRenderStats() returns cumulative per-draw counters since installation. boats and chestBoats count encounters before the world-context checks. poses counts eligible snapshot reads. relativeFrames and identityFrames count pivot and stack matches in Observe or Tilt. shifted counts changed Y arguments and tilted counts matrix scopes. Multiple render passes may count the same boat. These values cannot establish visible motion.

1. In a disposable world observe one regular and one chest boat in the same shot. If both encounter counters remain zero, the current renderer may bypass the explicit-position dispatch. Investigate that route before applying another hook. DataDrivenRendererV2::generateFrame is a batch entry and has no individual position argument.
2. Confirm poses advance with particles disabled and after leaving and rejoining. Verify the expected pack, anchor and time. Compare still water, crests, troughs, row turns, beaching and a landing. Check for snaps on budget misses.
3. Enable Heave first. Compare positions against an unmodified observer or host. Then test Tilt at several headings, from the front and side, with both boat types. Check chest, paddles, cargo and other actors for detached geometry or transform leakage.
4. Compare vanilla and Arke paths separately. Check both camera perspectives and hull clipping. Passenger alignment, water exclusion and first-person camera behavior still require their own verification.

## Observed on 27 December 2026, UTC

At 01:16 the dispatcher supplied three NaN target components for the unmounted camera. The position matched the interpolated boat position minus the independent context camera position. At 01:21 dev.17 showed a regular and chest boat rising and tilting in a thunderstorm. At one observation all 4,568 available poses passed the transform checks. Mounted third-person views later showed some draws falling back to vertical movement alone. Exact re-entry and passenger alignment require further checks.

At 01:44–01:45 UTC on 27 December 2026, dev.18d used actual draw positions for both hull and passenger. The regular boat at 45° and the chest boat at 0° each produced 2,397 samples in a thunderstorm with the Classic Bliss 3LR export. The regular boat moved between -0.8904 and +0.6378 blocks, rolled and pitched in both directions and returned from five airborne intervals. The chest boat moved between -0.6042 and +0.5792 blocks with both tilt axes active and three returns. In the last full counter snapshot 4,762 of 4,762 hull draws applied tilt. The Java comparison showed crest-following motion and tilt. Exact contact timing uses the reference formulas. Random weather differs between games. Passenger and water exclusion tests are tracked separately.
