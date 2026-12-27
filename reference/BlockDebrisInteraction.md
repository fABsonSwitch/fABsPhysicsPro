# Local debris controls and physical wind

## Optional input

The native root of `block-debris.json` accepts an optional `input.grabKeyCode`. Set it to 0 to leave grabbing unassigned. The integer 71 maps to G. Codes 1 through 7, Escape, negative numbers and values above 254 are rejected. A fresh profile, a legacy file without this section and a new Java import all default to 0. The Java export leaves keyboard configuration untouched.

[BlockDebrisGrabInput.h](../src/client/BlockDebrisGrabInput.h) provides a removable LL KeyInputEvent listener. The key starts unassigned, matching both supplied Java loaders. An explicitly configured keyboard code registers one non-consuming listener. Escape cancels and an interrupted press cannot reacquire on repeat. No key history is recorded. While gameplay input is unavailable the listener ignores new presses and accepts an outstanding release to clear state. The event stores button state only. Selection and motion run on the client level thread.

Use a `grab::WithGrab<sound::ClientFeedback>` instead of the plain sound sink and own a separate `grab::GrabInput`. Call `enable(code)` once on enable. Before stepping the world, call `sample(player,events.joint,client.world.bodies())`. Use `reset(events.joint)` on world loss and require `disable(events.joint)` before unload. The controller has no authority over players, inventories, server blocks or other actors.

A press checks the nearest static intersection against the same loaded collision shapes as the debris solver. A missing cell blocks picking. The selected dynamic hit must be strictly nearer than the wall and within five blocks. Subsequent motion uses the physical collision solver. The controller does not teleport the center through an obstacle. The approximation retains the existing solver's collision limitations. Camera validity, sampling and live constraints still need an in-client test.

## Wind

Fabric and Forge v190b both run BoxRigidBody through BasicRigidBody.updatePhysics and IRigidBody.updatePhysics. Bodies must be active, dynamic, unfrozen, attached to the scene and simulated. Wind applies before the sleeping-state check. The sheltered sample uses the floored world position. With wind enabled and local strength above 0.001, the velocity change is direction times 0.35 times strength, with the vertical component scaled by another 0.2. This is mass-independent, with automatic wakeup and no multiplication by elapsed time.

[BlockDebrisWind.h](../src/BlockDebrisWind.h) uses the existing WindShelter and windVelocityDelta helpers. [BlockDebrisWindClient.h](../src/client/BlockDebrisWindClient.h) borrows the live dimension and already-advanced WindDomain for one client tick. Construct `wind::Tick step(player,dimension,config,field,events)` and pass `&step` to the simulation. Each fixed substep applies wind, then delegates grabbing and sound callbacks. The Bedrock approximation uses the local heightmap, opaque full-block flag and full-face support, skipping air, liquids and vanilla leaves. Missing columns and cells receive no force. The per-tick limits are 2048 column fetches and 32768 cell reads. Diagnostics distinguish exposure, shelter, wakes, unavailable cells and limits. Heights are refreshed on every client tick.

## Verification

- [Key state](../tests/block-debris-grab-key.cpp) passed unassigned binding, unrelated and canceled events, repeat, release/re-press, Escape and focus transitions.
- [Wind](../tests/block-debris-wind.cpp) passed per-step gain, mass independence, negative-coordinate flooring, shielding, leaves, unavailable terrain, activation threshold, wakeup and chained callbacks.
- Both tests passed MSVC C++20 /W4 /WX /fp:strict. The combined input, audio, wind and simulator invocation passed an isolated LL 26.60.14 syntax check. These checks do not establish live camera coordinates, physical input delivery or visual parity.
