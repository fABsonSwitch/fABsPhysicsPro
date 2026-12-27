# Boat spray and impacts

The v190b ocean mixins distinguish horizontal wake, entity water entry, and a boat returning to a wave. The stock wake uses the boat heading and velocity. The entry effect starts at 0.25 blocks per tick and caps at 75 drops. The wave effect requires an airborne transition below −0.11 vertical heave velocity and has a separate 75–150 range. Sticky entities bypass that wave effect.

On Bedrock, client motion can be interpolated with no reported speed. [Wake.h](../src/Wake.h) recovers horizontal travel. [WaterEntry.h](../src/WaterEntry.h) estimates vertical entry speed only for stock boats with zero reported speed and two consecutive consistent falling positions. It ignores single teleports. A missed sample can still change the spray strength.

## Windows client checks

- A private input test held the mounted oak boat's movement between simulation ticks, turned, then released it. With surface follow on, speed reached 0.378 blocks per tick and yaw changed from 90° to 13.9°. The boat coasted to zero speed by tick 140. The wake followed the turn, producing 419 drops over 74 active ticks and fading at rest. The test input was removed.
- With surface follow off, dev.40 recovered three unoccupied falls from 10 blocks above the water. The three entries generated 71 drops in total. Two independent wave contacts generated 160.
- On dev.41 at 3440×1440 with a private 3LR layered FFT export, a close view of a fourth drop showed one white spray plume on contact. The hull resurfaced and the plume cleared. No second plume was apparent in the captured sequence. Spray opacity was set to 0.5. Earlier trials exercised a chest boat and scripted reversal.

The automated [wake](../tests/wake-effects.cpp) and [entry](../tests/entry.cpp) tests cover velocity, impact thresholds, interpolation and duplicate observations. This does not measure pixel equality, audio, custom hulls, other shader loaders or multiplayer.
