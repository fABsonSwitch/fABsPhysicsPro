# Performance controls

Open **ModMenuBE → fABs’ Physics Pro → Performance**. Changes apply on the next client level tick. The defaults retain the existing solver budgets. Lower values reduce the amount of work allowed and can change the appearance of a crowded scene.

| Control | Default | Effect |
| --- | --- | --- |
| Remove distant debris | Off | Removes existing debris outside the Blocks activation range. Held pieces stay until released. At 320 blocks or more the range is unlimited. |
| Debris collision checks | 128 | Each 25 ms simulation step gets a shared budget equal to the live body count multiplied by this setting. Zero skips collisions between pieces. Terrain collisions still run. |
| Live weather particles | 9,492 | Caps native batched precipitation and removes excess particles when lowered. The fallback path retains its separate budget. |
| Weather spawns per tick | 9,492 | Bounds attempts to fill the native batch during weather or camera changes. Lower settings fill storms more gradually. |
| Simulated banners | 24 | When lowered, the farthest cached banners return to normal Minecraft rendering first. Zero leaves all banners with Minecraft. |

**General** retains block simulation speed and the object limit. At normal speed two 25 ms steps run per 50 ms level tick. Zero speed pauses movement and aging. Reducing the object limit still works while paused. The next tick drops excess bodies oldest first, preserving the held body if any slots remain. Dropped bodies do not trigger expiry particles or sounds. Zero clears all debris. The native admission cap is 10,000 even with a larger configured limit.

**Blocks** controls the activation range for new break effects. Banner range remains in **Cloth**. The debug display under **Controls** can show client effects tick times and live weather and debris counts.

## Optional file

`performance.json` is created on the first saved edit. Omitted keys use defaults. Unexpected fields survive edits. Invalid files remain untouched and the default limits apply on startup.

```json
{
    "version": 1,
    "cleanupOutsideRange": false,
    "collisionChecksPerBody": 128,
    "weatherParticles": 9492,
    "weatherSpawnsPerTick": 9492,
    "activeBanners": 24
}
```

## Java comparison and verification

The supplied Fabric and Forge v190b 26.4 jars expose 10–30,000 physics objects and 0.1–3× speed in General. The Bedrock menu also supports zero, a 4× maximum and a block-specific simulation. Java defaults to one general worker per four logical processors and one cloth worker per eight, rounded down with a minimum of one each. The supplied profile selects four and two. The Bedrock adapters read terrain and actors on the level thread. No thread-count setting is exposed. The five performance controls above are native choices.

`tests/performance.cpp` checks 10,001 admission attempts, lowered limits while paused, held-body and range handling, pair exhaustion, weather refill and clearing, flag selection and live settings. With nlohmann JSON it also checks sparse saves, preserved fields and invalid inputs. These are offline tests. Actual frame costs, banner fallback and weather presentation require a client check.
