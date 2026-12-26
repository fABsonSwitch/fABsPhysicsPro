# Fabric 26.4 reference run

26 December 2026, UTC. One disposable Creative world, FPP Weather QA. Physics Mod Pro v190b (3.2.8), Fabric Loader 0.20.1 and Fabric API 0.169.4+26.4. The setup preset was skipped. Screens were checked at 3440 × 1440 after the initial windowed test.

| Time | Scene | Observation |
| --- | --- | --- |
| 23:17 | River near spawn | Clear skies changed to angled rain, then a darker sky and rain during thunder. |
| 23:17–23:18 | Snowy plains near −352, 68, −972 | Flakes varied in apparent size. Snow banks were rounded. A depression appeared around the player. Continuous walking tracks need a separate input test. |
| 23:19 | Ocean near 319, 66, −300 | An oak boat was visible on animated water. Wave crests changed as the storm arrived. |
| 23:22 | Same ocean, same boat, shaders enabled | Iris compiled the ocean, FFT ocean, liquid and smoke shaders. The boat tilted as the wave crests moved. Clearing the weather restored brighter water and sky. |
| 23:23 | Snowy plains, thunder, shaders enabled | Flakes and rounded snow remained visible. |

Shader run used Iris 1.12.5, Sodium 0.9.4 and Complementary Reimagined r5.10.1. Iris logged an ignored stone slab variant property. No manual changes were made to the shader pack.

These observations establish Java reference scenes only. The native geometry checks cover single-resolution adjacent cells. Terrain submission, mixed-detail borders, hull rendering, remote passengers, storm audio, desert dust, shader interaction and frame time still need Bedrock checks.
