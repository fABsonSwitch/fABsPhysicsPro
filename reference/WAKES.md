# ID 06 · Boat wakes and water impacts

Audited the supplied v190b Fabric and Forge 26.4 archives. The two loaders use different particle dispatch APIs. They agree on the emission math. The normalized disassembly matched for ocean `MixinEntity`, `OceanSplashParticle` and `SmallOceanSplashParticle`. Defaults in both `ConfigClient` classes enable particles with alpha 0.5, splash volume 1 and sticky entities off.

| Trigger | Java reference | Integration |
| --- | --- | --- |
| Wake | `MixinBoat.tick` requires IN_WATER, horizontal travel ≥ 0.1 and no physics-air state. 5 + 5 + 8 small droplet trials each require travel greater than the random draw. Only the second side scales its lateral kick by horizontal speed. | Use the direct Y offset at position + forward. No subtraction of smoothed heave. The emitter adds 0.35 and random height. |
| Entry and resurfacing | `MixinEntity` hooks the start of doWaterSplashEffect and also checks for wet-to-dry eyes at tick end. Absolute vertical speed ≥ 0.25 emits 15–75 particles over the accepted speed range. | Call `WaterContacts::observe(id,wet,eyesUnderWater)` once per actor per tick. Missing eye readings break continuity. Pass feet position and the current actor or vehicle physics offset to `emitEntry`. Body contact tracking approximates the Java event. |
| Hull impact | Any physics-air transition with updated vertical velocity below −0.11 and sticky entities off. The clamped ramp reaches 150 droplets and strength 1 at −0.25. | Set `impact.surfaceOffset = center` after the heave step using the raw wave sample. Emit at the original boat position with scale 1 and inherited X/Z velocity × 0.4. Audio uses the integrated heave instead. |

`OceanWorld.createWaterSplash` uses small droplets at indices 0, 3, 6 and so on with 1.25× lift. Only the square root for lift clamps strength to [0,4]. [Wake.h](../src/Wake.h) retains each droplet's kind. `splashStyle` takes an independent random float and bounded integer source. It supplies collision dimension, gravity, friction, color, 8–14 or 11–19 tick lifetime and `frame(age,partial)` for translucent size, alpha and roll. The reference applies −0.04 × gravity before moving, then friction 0.96 and removal on ground contact. [WaterEntry.h](../src/WaterEntry.h) exposes `splashCue` for the independent local ambient sound, including gain, randomized pitch and position. No assets are included.

[Portable regression](../tests/wake-effects.cpp) passed, along with entry, boat and shoreline suites. The synthetic 400-tick shore run produced 197 airborne ticks, 203 moving wakes and eight impacts. These checks cover calculations only. The audited client used a generic Bedrock WaterSplash particle. Live droplet rendering, audio, eye detection, wave alignment and replay behavior still require independent verification.

The dev.20b integration uses feet, direct bow samples, the raw centre sample for landing particles and the mounted pose offset for entry. In an isolated storm the client emitted 86 landing particles. Dropping from Y 77 produced 52 entry particles. The fallback still emits a single Bedrock particle type, so these counts do not establish visual parity. Non-boat heave and separate droplet styles need further testing.

## Bedrock observations

An open-water test on dev.23 reported no mutable particle objects for 96 emissions. In a temporary glass channel the unoccupied hull changed position with zero reported X/Z velocity. The adapter now uses one interpolation step for missing horizontal speed and rejects discontinuities larger than two blocks on this path.

In dev.24, a scripted impulse in open water yielded ten wake droplets. A lateral impulse produced 22. The separate landing burst sent 101 droplets through the custom path. Stopping the boat ended the wake. These are randomized counts from specific trials. The public effect uses a white pixel. The [local exporter](../tools/export_effects.py) can bind the four matching textures. The Fabric and Forge outputs matched byte for byte. The dev.25 local effect showed fine spray during forward and reverse pulses.

The chest provided a direction marker in the isolated world. At yaw zero the stern was west. At yaw 90 it was north. Apply a −90° heading adjustment to stock boat wave probes, pose axes, passengers, native exclusion geometry and spray. Registered custom boats retain their supplied heading. In dev.26 four headings passed the portable bow-origin checks. A 90° impulse showed bow spray in the game. The check covers controlled movement, with sustained rowing and solid contact expiry still unverified.

With the dev.28 client, a controlled oak boat reversal travelled 5.96 blocks by tick 33 and 12.07 by tick 65. Speed was 0.19 before stopping and zero at tick 85. Spray appeared during motion and stopped. External impulses isolate hull movement from player rowing.

In the dev.31 FFT test with a rider, controlled motion reached 5.93 blocks at tick 33 and 12.41 at rest at tick 85. Fine spray was visible on both sides while moving. On dev.32 an unoccupied boat ran beside a glass wall and the player dropped into the water alongside it. The combined session reported 622 custom droplets, 56 adjusted paths and four unavailable paths. This measures predicted contact selection, not the final screen position of every sprite. The controlled impulses are separate from sustained player rowing.
