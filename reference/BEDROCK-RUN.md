# Bedrock client test · early test archive

26 December 2026, 23:30–23:34 UTC · Minecraft 1.26.60.05 · LeviLamina 26.60.14 · Windows x64 · 3440 × 1440

The isolated Creative world ran with Physics Pro as the only extra native mod. The loader recorded load, enable and disable. All five generated settings files matched the [Fabric export](INTEGRATION.md#importing-a-java-profile) at native floating-point precision.

| Scene | Observed | Still open |
| --- | --- | --- |
| Rain and thunder | The sky darkened and rain appeared on the hillside. | Separate the native particles from vanilla weather. Compare shelter, wind and density. |
| Frozen peaks and ice plains | Blue streaks appeared alongside snow during a high-altitude transition. At the ice plains, flakes were visible without those streaks. The flakes cleared after the weather changed. | Check biome transitions, render deformed snow, and verify walking tracks. |
| Ocean in clear weather and thunder | The boat stayed level and the water stayed flat. In the [Fabric reference](FABRIC-RUN.md) the boat visibly tilted with passing waves. | Render water displacement and hull motion, align passengers and verify the water mask. |

The sample data APIs and automated geometry tests do not establish visual parity. Bedrock shader packs, independent weather audio, dedicated server gameplay and multiplayer have not been verified.
