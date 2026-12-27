# ID 12 · Optional water audio

[The exporter](../tools/export_water_audio.py) reads a locally supplied 26.4 v190b Fabric or Forge archive. It creates a new client resource pack. No assets are stored in source, installed, registered globally, or added to server and release packages. Keep the generated pack private and outside published artifacts.

```powershell
python -B tools/export_water_audio.py "path/to/supplied.jar" "build/audio-test/water-local.mcpack"
python -B tests/test_water_audio.py "path/to/fabric.jar" "path/to/forge.jar"
```

The output path must be unused. Locally verified output was `build/audio-test/fABsPhysicsPro-Water-Local.mcpack`, 95,281 bytes, SHA-256 `2b5a1ee9f20ccbaacb73e746d9ce72f796fc5c4893952ca313c7cb52bb67516b`. Header UUID `5d4c6553-af25-5e70-853c-e163a64ffeda`, pack version 1.0.0. Both archives produced identical output. Seven tests passed, including ZIP integrity, correct variant mapping, exact output membership and refusal of altered inputs or overwritten destinations. No game playback was tested.

## Sound events

`WeatherEffects` creates the variable-range event `physicsmod:splash_sound`. The archive sound declaration lists three equally weighted, nonstreaming mono 44.1 kHz Ogg Vorbis files. They contain 38,672, 43,143 and 38,513 samples respectively. The exporter checks the event and the three exact file hashes and retains all bytes without transcoding. The unrelated wind event is excluded.

The RP provides `fabsphysicspro.water.splash` in `sounds/sound_definitions.json` with ambient category and distances 0–16. Registering a named custom sound permits explicit local playback without overriding a vanilla trigger. See [Microsoft's Bedrock custom sound guide](https://learn.microsoft.com/en-us/minecraft/creator/documents/addcustomsounds). Once the optional RP is active, an isolated manual probe can use `/playsound fabsphysicspro.water.splash @s ~ ~ ~ 1 1`.

The 26.60.14 client headers expose `IClientInstance::getSoundEngine()` and `SoundEngine::play(name, worldPosition, volume, pitch, std::nullopt)`. Keep calls on the client with a valid engine, independent of the particle toggle. Pass [splashCue](../src/WaterEntry.h) values once per impact. The audio settings `oceanSplashVolumeNew` and `liquidComputeSoundVolume` both default to 1 and are 1 in the inspected Fabric profile.

| Trigger | Gain before user volume | Pitch |
| --- | --- | --- |
| Entry or eye resurfacing, absolute vertical speed ≥ 0.25 | Interpolate 0.075–0.5 over speed 0.1–2 with clamping | 0.7 + 0.4 × random |
| Boat air transition, updated vertical velocity < −0.11, sticky off | 0.8 × landing strength, which ranges from 0.5–1 | 0.8 + 0.3 × random |
| Qualifying rigid-body water impact, bounding sphere radius > 0.4 | Interpolate 0.25–0.7 over radius 0.4–2 with clamping | 0.7 + 0.4 × random |

Both MixinEntity paths use feet Y plus the integrated physics offset. BasicRigidBody uses its contact location. Java's local playback passes the distance-delay flag. Beyond 10 blocks ClientLevel schedules floor(distance / 2) ticks of delay. The Java sample's default attenuation is linear from zero to 16 × max(1, gain) blocks. The RP sets the default range only. Bedrock attenuation, extended ranges at nondefault volumes and delayed playback require native checks.

## Active liquid sources

`LiquidComputeSystem.playFlowSound` uses Java's built-in `minecraft:block.water.ambient` in the blocks category. The corresponding Bedrock event is `liquid.water` in [Mojang's vanilla sound definitions](https://raw.githubusercontent.com/Mojang/bedrock-samples/main/resource_pack/sounds/sound_definitions.json). The RP leaves that event alone.

Require a pending sound position, expired cooldown, configured liquid volume ≥ 0.01 and nonempty active source list. At each active block center use gain `(0.6 + 0.4 × min(1, pendingSpawnCount / 512)) × liquidVolume` and independent pitch `0.92 + 0.16 × random`. Apply the same distance delay. Set a shared cooldown of 0.75 seconds after the pass and decrement by nonnegative elapsed seconds. These sources belong to the liquid simulation. Avoid playing at every ordinary water block.

## Playback checks

Dev.47 with a private splash pack at gain 1 recorded a water entry and three successive boat drops. The listener was 22, 12 and 7 horizontal blocks from the drops. A pitch search over the first 100 ms of the three local sample files found normalized correlations of 0.85 at 12 blocks and 0.97 at 7 blocks. The nearer match was louder. No comparable match occurred at 22 blocks. Repeating with dev.48 at gain 0 produced a maximum correlation of 0.45 and zero custom event starts. Both runs recovered all three falls. These observations do not measure an exact attenuation curve or playback delay.

With splash gain still zero, a stick on the same block face started and stopped one flow source. A distinct flowing-water sound was audible during the active interval. The log recorded 182 flow cues. Only two of five short click attempts registered, so quick input still needs investigation. System volume was unchanged.
