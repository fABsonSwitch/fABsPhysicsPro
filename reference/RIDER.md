# Riders, camera and water inside boats · ID 05

[RiderPose.h](../src/RiderPose.h) computes a portable rider transform. [rider.cpp](../tests/rider.cpp) tests its geometry. No client hook or shader changed in this step. Live passenger rendering, first-person alignment and water exclusion remain unverified.

## Java 26.4 v190b evidence

The supplied Fabric and Forge JARs have matching SHA-256 hashes for the MixinEntity, MixinCamera, MixinEntityRenderDispatcher and OceanRenderState entries. OceanWorld.extractEntityOffset also matched across 219 nonblank disassembly lines after constant-pool index normalization. See [boat rendering](BOAT-RENDER.md) for hull motion and [waterline](WATERLINE.md) for immersion and picking.

- MixinEntity resolves the previous and current heave, roll and pitch through the vehicle chain. Interpolated getters return zero while stopOceanDisplacement is set. A direct AbstractBoat passenger receives the boat tilt. An indirect passenger still inherits heave. The external ship compatibility path uses a separate transform.
- MixinEntityRenderDispatcher extracts the state at the end of extractEntity and applies it immediately after the pose stack push in submit. A living passenger uses interpolated body yaw with angular wrapping. Other passengers use interpolated view yaw. Boat yaw comes from its interpolated view direction.
- Compute the pivot from the unmodified camera-relative rider draw position plus the difference between interpolated boat and rider world positions, adding 0.375 blocks on Y. Java takes the world difference in double precision before narrowing to float. This preserves the distinction between seats at large world coordinates when the source still provides doubles.
- The horizontal forward basis uses the negative radian conversion of rider yaw in degrees minus float π. The right axis is (forward Z, 0, −forward X). Let D be boat yaw minus rider yaw. The matrix product applies vertical heave, a translation to the pivot, Y rotation by −D, roll by the negative boat roll about forward, pitch by the positive boat pitch about right, Y rotation by D, and the inverse pivot translation. A column vector encounters the rightmost operation first. The yaw pair keeps the seat attached when the rider turns.
- MixinCamera adds interpolated heave alone to the aligned camera's Y. It preserves X, Z, yaw, pitch and roll. The Vivecraft first-person render branch also retains only heave. The optional external ship-camera branch bypasses the ordinary alignment. Neither behavior requires changing the passenger's authoritative coordinates.

## Native consumption

Use the existing six-argument ActorRenderDispatcher::render path for the rider draw. Keep this separate from the original hull branch. Resolve Actor::getVehicle() and accept direct BoatRideable or ChestBoatRideable mounts for tilt. Read the boat's runtime ID from the client pose table with the same frame alpha as Actor::getInterpolatedPosition(alpha) on both actors. For the rider's body yaw, Actor::getInterpolatedBodyYaw(alpha) is a virtual call on a live actor. The generated hook thunk is unavailable. For the boat, derive yaw in degrees from atan2(−view.x, view.z) on Actor::getViewVector(alpha), guarding a zero horizontal vector. Confirm the native yaw convention against the boat draw before use.

The isolated client observation from the integrating developer identified camera-relative draw positions and identity parent world matrices, with an invalid target parameter. Do not use that parameter to compute the rider pivot. Confirm the same coordinate convention for passenger draws separately. If the engine has already narrowed large coordinates, the transform cannot recover lost input precision.

```cpp
auto t = physics_pro::rider::transform(pose, drawRelative, riderWorld, boatWorld, bodyYaw, boatYaw);
if (t) {
    auto scope = stack.push(false);
    *stack.getTop()._m = glm::make_mat4(t->matrix.data());
    drawOriginalPosition();
}
```

This example assumes a verified identity parent matrix. Include glm/gtc/type_ptr.hpp for make_mat4. The returned matrix is column-major and includes heave. Do not also add the offset to the draw position. Leave unrelated draws untouched, restore the scoped stack and forward the original draw exactly once on failure. Pass tilt=false when matching a heave-only hull or the special heave-only branch. Reuse the render-time pose instead of requesting another simulation step.

For camera alignment, IClientInstance::getCameraActor() identifies the viewed actor. LevelRendererPlayer::setupCamera(mce::Camera&, float) is an MCAPI observation point. Compare camera Y before and after the original call with the viewed mount's interpolated pose and the fog pass's mCameraPos. Transform::cameraLift equals the double-precision heave. Apply that vertical offset once in an established camera-position path, preserving view orientation and camera collision. Do not rotate the view with the seat matrix or shift only the fog sample while leaving the view fixed. The renderer's mCameraPos, mCameraTargetPos and view matrices can represent different stages. Camera write ordering requires live verification.

## Hull exclusion is a separate pass

Both JARs contain an identical assets/physicsmod/shaders/include/water_mask.glsl entry. Their MixinLevelRenderer classes differ, but the observed renderWaterAfterTranslucentFeatures path binds the level's water-mask color texture as WaterMaskSampler with nearest edge-clamped sampling. The core ocean, ocean_v3 and liquid_composite fragment paths test the water fragment's device depth against the mask's red channel at the current pixel. They discard when the fragment depth is less than or equal to the mask value. This relies on the reference depth convention. It does not justify comparing an arbitrary Bedrock depth texture in the same direction.

Pinned LL exposes ActorRenderer::mHasWaterHole and LevelRendererCamera::mWaterHoleActorQueue. ActorRenderDispatcher::renderWaterHole and ActorRenderer::$renderWaterHole are both MCNAPI. The queue is diagnostic state and conveys no camera-space mask depth. The portable rider matrix cannot move that mask. A supported mask pass or a verified pack-specific depth input is still required. Avoid deleting entire water blocks or changing collision to hide water under boats.

## Checks

The isolated Windows clang-cl C++20 test passed with /O2 /W4 /WX. It covers tilt signs and rotation order, pivot invariance, double-precision camera lift, heave-only behavior, invalid input and 42 combinations of rider and boat headings for two seats near ±30 million blocks. The reference rotates through the boat's local X and Z axes independently of the implementation's rider-axis composition. The positional tolerance is 0.00002 blocks for these camera-relative samples. GLM and Java GPU float operations can round differently.

Live checks should compare regular and chest boats in first and third person, two passengers facing apart, yaw wraparound, mounting and dismounting, and the near and far hull interiors at both crest and trough. Repeat in stock graphics and Arke. Verify the server still reports the original mount and rider positions.

## Live observations

On 27 December 2026 at 01:35 UTC, dev.18b routed passengers with an active pose through the explicit-position dispatcher. The rear view showed a seated rider but only five of 4,288 passenger draws passed the exact origin check. At 01:40 the bounded seat check in dev.18c kept a rider visible from behind the normal boat and in both views of the chest boat. The adjacent chest boat obstructed the forward camera on the regular boat. The same camera discrepancy reached 0.308 blocks on hull draws. The renderer now uses the supplied camera-relative draw position on the unspecified-target path for both hull and passenger, with a half-block rejection bound. Zero-origin hand passes are excluded.

At 01:44 UTC dev.18d rendered both sides of the rider on the regular boat after separating the two boats. Across 650 draws per boat, 1,300 hull tilt scopes applied. In the same sample, 277 passenger tilt scopes applied to 318 rider encounters including first-person zero-origin draws. The front camera dipped below the wave surface at a downward viewing angle and returned to air. Interior masking and multiple passengers still need independent tests.
