# Liquid marker preparation

The marker path now defers each two-step history lookup until after culling and selection. A one-cell halo and a bounded occupancy bitmap answer the same six neighbor queries as the hash classifier. The bitmap uses at most 256 KiB of logical storage and wide spans still use the hash. Both paths preserve complete pass counts, deterministic midpoint sampling, interpolation and submission order.

Within a single synchronous draw, the first radius always writes to the current MoLang variable map. Subsequent markers with the same radius reuse that value. The next radius change always writes. The variable map is passed by const reference to `addParticleEffect`. No setting is reused across draws. The stock fallback also reuses the four hashed variable names. No shader, particle asset or solver changes are needed.

[liquid-draw.cpp](../tests/liquid-draw.cpp) tests live solver snapshots with simulated air, a floor and a corner. Additional cases cover dense occupancy, sparse wide spans, large coordinates, invalid inputs, interior thinning, mixed radii and empty frames. The standard build compares the two ways to join history. For a complete pre-change comparison, copy the original `class SurfaceFilter {` through the end of the original LiquidSurface.h into a temporary LiquidDrawBaseline.h, prefix with `namespace physics_pro::liquid {` and rename the class LegacySurfaceFilter. Add the temporary directory to the test's include path.

Strict MSVC and clang-cl comparisons matched every emitted marker field bit for bit and every statistic. At 3,072 particles, a 1,024 marker budget and default settings, each test used 30 successive streams of two 25 ms simulation steps with five alternating draw comparisons per snapshot. The median preparation times in microseconds were as follows.

| Scene | MSVC before | MSVC after | clang-cl before | clang-cl after |
|---|---:|---:|---:|---:|
| Air | 143.3 | 102.1 | 120.5 | 78.0 |
| Floor | 142.6 | 94.5 | 121.2 | 80.4 |
| Corner | 169.3 | 98.9 | 204.8 | 120.5 |

The test excludes solver time, MoLang calls and native particle submission. Each uniform-radius batch issued one radius write instead of 1,024 in the model. That saves 1,023 of 4,096 variable assignments. The 1,024 effect calls remain. In-game timing and visuals require separate checks with the shader marker and the fallback pack, including the end of a draining stream as radii shrink.
