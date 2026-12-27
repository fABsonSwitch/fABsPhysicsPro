# Classic water in Bliss

This experimental exporter creates a separate shader pack for local testing. The original pack stays in place. Tested on Windows at 3440 × 1440 with Arke 0.1.9, LLLayerRidge 0.1.3-beta.1 and Bliss 2.1.2 3LR.

## Try it

From the project root, run the exporter with Python 3. Use the paths to your own pack and an unused destination. Place the output ZIP in Arke’s shaderpacks folder, refresh the list, select the new pack and apply. Select the original to restore its water.

```powershell
python tools/export_bliss.py "Bliss-v2.1.2-3LR.zip" "Bliss-Classic.zip" --depth --hull
```

Install the dev.15 client or newer and keep `oceanPhysics` enabled. Restart Minecraft after selecting the generated ZIP or switching back to another pack. The client checks for the exporter's ZIP comment during startup. The startup log should include `Classic water enabled for the selected Arke pack`.

Use `--origin X Z` for a fixed reference chunk origin. Default coordinates are 0 0. The optional `--detail` setting accepts 0 through 1. Geometry always uses 13 bands. Shading uses 13 through 48. The exporter refuses conflicting shader resources and an existing destination. Omitting `--depth` produces the older shader-only experiment with constant deep-water strength.

The optional `--hull` argument adds a [boat mask](HULL-MASK.md) to the Overworld. It reserves color target 23 and entity mapping 19781. The mask is specific to this Bliss layout. Omit it on unsupported versions.

## What works

The Overworld water pass displaces vertices vertically. The shader uses a 2 × 1 floating point history buffer and reads the world time on each rendered frame. The native simulation reads the same tick and the exported origin. Speed and height follow rain and thunder strength. The integrated time keeps the wave phase continuous during changes in weather. The [reference notes](CLASSIC-OCEAN.md) describe the CPU calculations.

## Shoreline measurements

The client measures exposed source water at its actual block height, including above and below sea level. During terrain construction it reads the depth and overhead clearance, then checks nearby columns up to 32 blocks away. The [terrain cache](../src/OceanTile.h) reuses measurements within a section. The exported shader reads the result from the alpha channel of the water vertices. Missing terrain counts as an obstruction.

## Limits and remaining checks

Mixed-height flowing water, waterlogged blocks, edits beyond the rebuilt section and boundaries with unloaded terrain still need work. Kelp can stick out, and waves can pass through boats. A frozen daylight cycle also stops this clock. A mid-session shader reload can lose the running weather history. The current adapter needs a restart after a shader change. The shader is separate from both native ZIPs. It cannot read native settings directly.

## Comparison on 26–27 December 2026, UTC

| Time | Build | Observed |
| --- | --- | --- |
| 23:56 | Fabric 26.4, v190b, Iris and Bliss 2.1.2 | Moving crests and changing boat angle in clear weather and thunder. |
| 23:58 | Client dev.11, shader 12a | Moving water in Arke. The original time formula could jump on weather changes. |
| 00:03–00:05 | Client dev.12, shader 12b | First launch stalled before world load. Retry reached the menu and exposed an invalid format declaration. |
| 00:06 | Client dev.12, shader 12c | Moved the format to shader metadata. Arke compiled the new clock pass. Visible moving crests returned. |
| 00:08–00:09 | Client dev.12, shader 12d | Measured 16 samples during clear weather, thunder and clearing. Restored 12c afterwards. |
| 00:28–00:31 | Client 12i | Tagged 855,079 water surfaces. Observed depths from 0 to 32 and visible ridges near the beach. |
| 00:32–00:38 | Client 12j | The neighbourhood filter removed the sharp transition in the island view. |
| 00:44 | Client dev.13, depth export | Confirmed active pack selection and moving wave crests in clear weather and thunder. The boat remained independent of the shader clock. |
| 00:51–00:55 | Client dev.14, depth export | Tested the island shore, a river and a raised pool at Y 126. The deep centre had visible crests. The one-block shelf and the low ceiling stayed calm. Water met a stone column spanning four chunks without visible gaps from above. |
| 00:54–00:55 | Original Bliss 3LR in the same client | Bright streaks at the low-angle waterline and a clipped bank seen from above also occurred with the original pack. The native terrain hook remained loaded during this comparison. The cause remains open. |

The optional `--probe` flag adds a black and white strip for local measurements. It evaluates the same wave function at a fixed local point (3, −5) in the final shader pass. The first row of seven 24-bit words encode a marker, time, speed, height factor, vertical displacement and the two horizontal slope components. Sampled speed and height settled at 0.9 and 0.7 in clear weather and 1.1 and 1.1 in thunder. Compared with a double-precision evaluation at the decoded times, maximum absolute displacement error was 0.000088 blocks and maximum slope vector error was 0.00138. These are single-point shader measurements. They do not measure vertex positions across the full terrain mesh.

## Clock comparison on 27 December 2026, UTC

The second measurement row contains the time of day, day, frame number, elapsed frame clock, frame duration, rain and thunder. Compare the shader phase to the native sample with the same day and time. Ignore any sample whose first-row marker has been obscured by a menu.

In dev.14, the shader phase went from 2.66 seconds behind the native phase to 6.04 seconds ahead across a pause. In dev.15, the first eight paired clear-weather samples differed by less than 0.00003 seconds including a pause and a time command. The next thirteen samples during thunder and clearing differed by at most 0.00803 seconds. A later clear sample differed by 0.00019 seconds. This compares tick phase only. It excludes fractional frame motion and latency between simulation and presentation. These measurements used a fixed origin of 608, −3552 and the local test world with normal daylight progression.
