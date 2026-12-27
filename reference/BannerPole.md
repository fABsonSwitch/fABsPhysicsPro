# Standing banner collision

The standing banner’s wooden post and crossbar now use a common block-base transform for drawing and collision. The old collision boxes started half a block above the visible post. The cloth still uses its own shifted and tilted attachment. Wall banners retain their existing collision model.

The supplied v190b Fabric and Forge 26.4 `BannerConstraint` checks unlocked cloth points against model cubes at each substep. It expands the boxes by 0.075 model units and assigns 0.6 contact friction. The native solver keeps its existing banner damping and 25 iterations. The standing support uses the Java expansion and a front-facing contact plane. This is a conservative approximation for cloth attached to the front of the rail. Under heavy pressure it can keep a wider fold in front than an unrestricted wrap around the pole.

The projected point check replaces two generic box checks. Once after player and terrain contact, a fixed 9 × 17 grid check separates whole cells overlapping the wood. It preserves the nine pins. Moving corners along the front normal leaves the horizontal and vertical overlap tests unchanged. Rendering checks one interpolated grid for all layers and skips the fitted sprite rectangle if it would re-enter the wood. The added work uses fixed-size local storage.

## Offline comparison

`tests/banner-pole.cpp` drives all 16 standing rotations for 48 ticks each. Wind strength is 1.4, the wind changes direction and a player collider presses on the cloth for eight ticks. The test clips triangles against the interiors of both visible beams at quarter, half, three-quarter and full tick positions.

| Measure | Earlier solver | Revised solver |
| --- | ---: | ---: |
| Triangles tested | 786,432 | 786,432 |
| Triangles entering wood | 36,047 | 0 |
| Mean simulated tick per banner, microseconds | 181.6 | 182.7 |

These timings are from one local MSVC C++20 optimized run and exclude drawing, terrain reads and player discovery. The comparison tests the emitted cloth triangles before the native sprite conversion. The existing cloth and banner tests also passed. In the client, inspect the lower post and crossbar from both sides in strong wind, press into the fabric, then release it. Gaps between sprites, shader behavior and final frame time require that client check.
