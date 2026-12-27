# ID 32 · Debris contact audio

## Source checks

Both supplied Physics Mod Pro v190b archives report 3.2.8 for Java 26.4. The Fabric and Forge disassemblies of `physics.sound.ContactSimulationCallback` matched. The relevant instructions also agree in `config.ConfigClient`, `physics.settings.SoundSettingsScreen`, `physics.StarterClient`, `physics.DynamicsWorld` and `physics.sound.SoundParameters`. The archive classes were inspected without launching either mod.

The Java field `impactVolume` loads and saves as `soundVolume`. It defaults to 1. The slider covers 0 through 2 in increments of 0.01. The supplied Fabric profile used 1. The Bedrock rule book already maps this to the same field and validates the slider range. The Java callback itself only rejects nonfinite values and values below 0.01. A manually edited value above 2 is therefore outside the Bedrock configuration contract.

1. Box, sphere and convex bodies request a contact report above force 0.25. The callback requires a newly crossed threshold and examines at most 64 points for each reported pair. Float components are squared and summed in single precision, then promoted to double. The first largest finite value wins.
2. Normalize squared impulse from 0.00002 to 0.0015 and clamp to 0 through 1. Multiply by impact volume. Only finite positive gain reaches sound selection.
3. Each eligible actor must be strictly more than 500,000,000 ns beyond its last contact sound time. Both eligible actors receive a timestamp. The second actor supplies a sound only if the first supplied no sound set. A present set without a hit event stays silent.
4. Convert the gain to float and multiply by (block volume + 1) / 8. SoundParameters clamps the result to 0 through 1. Pitch is 0.85 plus 0.3 times a random float in [0,1). Add the float contact coordinates to the double world offset. Reject positions that are nonfinite when converted to float.
5. One cue is allowed per fixed simulation update. DynamicsWorld resets the budget after simulation. StarterClient switches to 20 updates only when Java Sound Physics Remastered is present. The native callback uses the ordinary one-update period.
6. The callback uses a local positional sound on the blocks channel with distance delay enabled. In the matching Java 26.4 game archive, `ClientLevel.playSound` measures distance from the main camera. At squared distance up to 100 it plays immediately. Otherwise `SoundManager.playDelayed` receives a truncated integer number of sound ticks equal to distance divided by 40, then multiplied by 20. The engine adds that delay to its current tick. The original source position, pitch and gain survive the wait.

The [earlier block registry comparison](BlockDebrisGrabSound.md) covers all 138 Java sound sets. At a saturated impact and slider 1, ordinary blocks request 0.25. Anvils and bells request 0.1625. A deliberate missing hit event on a silent block is counted separately. The Bedrock adapter uses the active pack’s hit mapping, so event material, pitch variation, mixing and attenuation depend on the installed resources.

## Portable changes

[BlockDebrisSound.h](../src/BlockDebrisSound.h) now exposes the same float squared-impulse calculation to both the native-facing filter and the portable callback. This removes an inconsistent rejection when double precision lies just below the lower cutoff and the Java float sum lies above it. It also implements the camera distance delay including the strict ten-block boundary.

[BlockDebrisContacts.h](../src/BlockDebrisContacts.h) retains `begin(volume)` for callers without a listener. The new `beginAt(listener, dimensionToken, volume)` advances pending cues once per client level tick and samples the listener for new impacts. No game object or body pointer is retained. A queue entry owns its hit event name and cue. Missing or silent events no longer advance the pitch random sequence. The local random generator preserves the pitch range without reproducing Java’s global random stream.

## Client integration

The client now calls `beginAt` before advancing the solver. For a finite camera position within eight blocks of the local player’s eyes the call is equivalent to the following. Otherwise the client uses the eye position to avoid calculating the delay from an invalid render origin. That fallback approximates third person.

```cpp
auto const& listener = client->getCamera().mPosition.get();
blockAudio.beginAt({listener.x, listener.y, listener.z},
                   reinterpret_cast<std::uintptr_t>(dimensionHere),
                   settings.blocks->soundVolume);
```

Call it once per client level tick, including ticks without a body contact. Avoid advancing the queue per frame or per physics substep. Keep the existing `finishStep()` budget reset after each solver step. Call `blockAudio.reset()` if the local player disappears, the feature is suspended or the level exits. The queue also clears on dimension changes, invalid listeners, missing dimension tokens and mute. Dropping pending cues when the slider is muted is a deliberate local choice. The limit is 256 delayed cues. Overflow increments `limited`. Counters `delayed`, `discarded`, `silent`, `played` and `unavailable` distinguish queue admission, cancellation, intentional silence and playback handle status. `queued()` returns pending count.

The helper leaves attenuation to Bedrock. The Java engine applies resource-specific attenuation at playback. A fixed 16-block cutoff at submission would discard delayed sounds that could become audible as the listener moves. The existing contact solver approximates PhysX manifolds, combines terrain contacts for each body and estimates force using the normal impulse divided by 0.025 seconds.

## Checks and limits

The isolated [sound](../tests/block-debris-sound.cpp), [contact](../tests/block-debris-contacts.cpp) and [grab tap](../tests/block-debris-grab-tap.cpp) tests passed MSVC C++20 /W4 /WX /O2 /fp:strict. They covered the float cutoff, distances of 10, just over 10, 12 and 16 blocks, delayed ordering, listener movement, large coordinates, retired bodies, multiple physics substeps, cancellation, muting and queue saturation. Existing cooldown, source selection, volume, silent-material and resting-body tests also passed.

The dev.66 client reported 367 contact crossings and 70 successful sound starts. Four cues were delayed and none discarded. A live check should isolate the sound of a single landing from mining or shattering. Compare one ordinary block with volume 0, 1 and 2 at a fixed distance, then repeat with an anvil or bell. At 12 blocks expect a six-tick delay from a successful contact event, about 300 ms at 20 client ticks per second. Check third-person positioning separately. A successful engine handle does not confirm audible output. Actual event playback, wall-clock timing and cross-dimension resets still need live verification.
