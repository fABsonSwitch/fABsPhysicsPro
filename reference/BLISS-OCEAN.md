# Classic water in Bliss

This experimental exporter creates a separate shader pack for local testing. The original pack stays in place. Tested on Windows at 3440 × 1440 with Arke 0.1.9, LLLayerRidge 0.1.3-beta.1 and Bliss 2.1.2 3LR.

## Try it

From the project root, run the exporter with Python 3. Use the paths to your own pack and an unused destination. Place the output ZIP in Arke’s shaderpacks folder, refresh the list, select the new pack and apply. Select the original to restore its water.

```powershell
python tools/export_bliss.py "Bliss-v2.1.2-3LR.zip" "Bliss-Classic.zip"
```

Use `--origin X Z` for a fixed reference chunk origin. Default coordinates are 0 0. The optional `--detail` setting accepts 0 through 1. Geometry always uses 13 bands. Shading uses 13 through 48. The exporter refuses conflicting shader resources and an existing destination.

## What works

The Overworld water pass displaces vertices vertically. The shader evaluates its own 1 × 1 floating point history buffer every rendered frame. Speed and height follow rain and thunder strength. The integrated time keeps the wave phase continuous during changes in weather. The [reference notes](CLASSIC-OCEAN.md) describe the CPU calculations.

## Limits

This pack targets the sea-level surface only. It treats the whole surface as deep water. Shallows and obstructions do not yet reduce wave height. The [cached column mask](OCEAN-MASK.md) has only been tested separately. Kelp can stick out, and waves can pass through boats. The shader clock is independent of the native simulation and can advance in the pause menu. Reloading the shader resets its clock. Native settings do not control the shader. The shader is separate from both native ZIPs.

## Comparison on 26–27 December 2026, UTC

| Time | Build | Observed |
| --- | --- | --- |
| 23:56 | Fabric 26.4, v190b, Iris and Bliss 2.1.2 | Moving crests and changing boat angle in clear weather and thunder. |
| 23:58 | Client dev.11, shader 12a | Moving water in Arke. The original time formula could jump on weather changes. |
| 00:03–00:05 | Client dev.12, shader 12b | First launch stalled before world load. Retry reached the menu and exposed an invalid format declaration. |
| 00:06 | Client dev.12, shader 12c | Moved the format to shader metadata. Arke compiled the new clock pass. Visible moving crests returned. |
| 00:08–00:09 | Client dev.12, shader 12d | Measured 16 samples during clear weather, thunder and clearing. Restored 12c afterwards. |

The optional `--probe` flag adds a black and white strip for local measurements. It evaluates the same wave function at a fixed local point (3, −5) in the final shader pass. The seven 24-bit words encode a marker, time, speed, height factor, vertical displacement and the two horizontal slope components. Sampled speed and height settled at 0.9 and 0.7 in clear weather and 1.1 and 1.1 in thunder. Compared with a double-precision evaluation at the decoded times, maximum absolute displacement error was 0.000088 blocks and maximum slope vector error was 0.00138. These are single-point shader measurements. They do not measure vertex positions across the full terrain mesh.
