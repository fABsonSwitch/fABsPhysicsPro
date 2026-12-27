# IDs 12 and 57 · Active liquid-source audio

The two supplied 26.4 v190b JARs have byte-identical LiquidComputeSystem, LiquidCompute, WaterController, LiquidSourceInput and LiquidVoxelWorldBridge classes. The inspected Fabric profile sets liquidPhysics on, liquidComputeAmount 4 and liquidComputeSoundVolume 1. The existing [private splash exporter](WATER-AUDIO.md) covers a separate event. Java flow uses the built-in block water ambience. [LiquidAudio.h](../src/client/LiquidAudio.h) requests Bedrock's built-in `liquid.water`. No additional JAR audio, RP registration or sound replacement is needed.

## Simulation handoff

Use one `physics_pro::liquid::ClientFlowAudio` on the client level thread. Keep backend data on its owner thread and deliver only immutable source and particle-count changes in simulation order.

1. Call `audio.levelTick(dimensionKey, listener)` once per client tick, before replaying new simulation steps. Call `audio.reset()` at exit and world loss.
2. Java's rising use input while sneaking with a stick toggles a custom source. It checks the adjacent block before the selected block. A miss can remove an existing source within a six-block ray against source boxes expanded by 0.25. These are ID 55 interactions. In the absence of a compute source, no ordinary pool or river should trigger this scheduler.
3. The compute controller stores the adjacent outlet block and a direction code. [batch](../src/LiquidFlowAudio.h) yields the spawn block one step opposite the outlet direction and requested count. A fresh source requests two groups of 16 × amount. Each active fixed step requests another 13 × amount. The default is 128 initial particles then 52 per step. Record only actually accepted staging counts via `audio.flow.accepted(spawnCell,count)`.
4. Register and remove outlet keys with `audio.flow.add(key)` and `audio.flow.remove(key)`. Preserve Java ordering. Liquid.add calls controller initialization before LiquidCompute.registerSource. The first accepted spawn on a fresh voxel bridge seeds its anchor via noteSource → addSource, then registration adds the outlet block. Both can occur in the active set. Later accepted batches do not seed extra positions. Clear the anchor and sources together on reset.
5. At each 0.025-second physics step call `audio.step(liquid::Backend::Ready,listener,volume)`. Waiting preserves staged particles while geometry or a frame is unavailable. Failed clears staging after advancing cooldown. Unsupported clears staging before cooldown. A ready step consumes pending data even when playback is suppressed.

## Evidence and limits

The Java update accepts up to 131,072 staged particles. On a ready step with a nonempty accepted batch and active set, configured volume at least 0.01 and no remaining cooldown, every active block center gets one local event. Gain is (0.6 + 0.4 × min(1, count / 512)) × volume, with independent pitch 0.92 + 0.16 × uniform random. The shared 0.75-second cooldown covers 30 fixed steps. Beyond 10 blocks the scheduler delays playback by floor(distance / 2) client ticks. Like the current splash path it prefilters beyond 16 × max(1, gain). Bedrock decides final attenuation. The portable adapter limits active positions and queued cues to 256 each.

## ID 57 range and volume audit

SoundSettingsScreen is byte-identical across the supplied v190b loaders. Liquid flow has its own slider from 0 to 2 in steps of 0.01, default 1. LiquidComputeSystem.playFlowSound requests WATER_AMBIENT in the BLOCKS category with distance delay enabled. The installed 26.4 asset index 36 maps block.water.ambient to a single liquid/water entry. SoundEventRegistrationSerializer gives that string entry an attenuation distance of 16. Sound.getAttenuationDistance(float) multiplies by max(1, volume).

ClientLevel.playSound uses the main camera for the delay. ClientSimulation now uses the local camera, falling back to the player eye for nonfinite positions or a discrepancy over eight blocks. The fallback is a native guard for stale camera state. The client rechecks distance when a delayed cue reaches playback. For bounded queues, it still filters out-of-range cues before scheduling. A listener moving toward a previously distant source can therefore miss a Java cue. Actual falloff, channel policies and gain above one depend on Bedrock's sound engine.

[liquid-flow-audio.cpp](../tests/liquid-flow-audio.cpp) passed MSVC C++20 /O2 /W4 /WX /fp:strict. It checks the two initial keys, removal, default counts, saturated gain, mute threshold, 30-step cadence, backend waiting and failure, camera offsets, stale camera fallback, movement during delay, range, capacity and resets. The 2× saturated case schedules positions at 31 and 32 blocks and excludes 33. With 52 staged particles and volume 2, the reach is about 20.5 blocks. The client runtime passed an isolated clang-cl syntax check against the pinned 26.60.14 SDK.

For a live check, isolate one active source and compare flow volume 0, 0.01, 1 and 2 independently of ocean splash volume. Compare first- and third-person camera distance near 10 and 16 blocks. A sustained amount of 40 gives 520 requests per step, enough to reach the saturated gain. Compare the 32-block cutoff at volume 2 and listen for stale delayed cues after changing dimensions. Actual playback and attenuation remain unverified by these tests.

In an isolated dev.122 session with default volume, two source clicks generated 58 flow cues. Running water was audible in the active recording and absent from a follow-up sample after removing the source. Ambient sound remained in both recordings. The comparison does not establish the attenuation curve.
