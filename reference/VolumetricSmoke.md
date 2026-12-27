# ID 59 · Volumetric smoke trial

Select Volumetric under Smoke in ModMenuBE and restart Minecraft. Pixelated is the default. In a dev.126 Bliss 3LR session with a campfire and open flame, the client reported 2,438 simulation ticks, 3,099 peak cells and no coarsening retries. Stock campfire puffs remained visible.

## Reference and choices

Both supplied v190b 26.4 loaders have identical RayMarcherEffect, SmokeVolumeRenderer, Bezier, GL splat, GL resolve and raymarch entries. The simulation equations were traced in Fabric's SmokeDomainVolumetric, SmokeParticleDomain and SmokeParticle. The renderer uses a different simulation clock and lifetime from pixelated smoke.

| JSON key | Default | Behavior |
|---|---:|---|
| smokeVolumeFire | 0.25 | Chance per 25 ms step for each active fire. Campfire, Blaze and other rates remain shared. |
| particleLifetimeSmokeVolumetric, particleLifetimeVarianceSmokeVolumetric | 60, 15 | Lifetime plus positive random variation in seconds, minimum two. |
| particleDespawnTimeSmokeVolumetric, particleDespawnTimeVarianceSmokeVolumetric | 0, 2.5 | Maximum remaining lifetime upon open-air exposure, minimum two seconds. |
| smokeVolumeBaseScale | 0.85 | Radius multiplier from 0 to 5. |
| smokeVolumeColorRed, smokeVolumeColorGreen, smokeVolumeColorBlue | 0.2, 0.175, 0.15 | Independent smoke tint components from 0 to 2. |
| smokeVolumeShadowStrength | 0.5 | The Java puffiness control changes optical depth along the light direction. |
| smokeVolumeShadow | true | The CPU path explicitly honors this switch. The traced Java raymarch path reads shadow strength independently. |
| smokeVolumeQuality2 | 2 | Five steps. Java divides output width and height by 16, 8, 4, 2 or 1. The CPU adapter maps the same ordering to finer density sampling. |

The physical solver shares the source discovery, neighborhood forces and weather wind in [Smoke.h](../src/Smoke.h). A native tick executes two 25 ms steps with 5 ms increments of the turbulence and buoyancy clock. Volume particles use spherical box contacts with two projection passes, up to four substeps and a normal rebound factor of 0.95. The CPU simulation keeps at most 6,000 active volume particles, replacing older slots at capacity. Native terrain safety checks and finite neighborhood work limits still apply.

The volume renderer follows the Java size and density ramps, including the two-second cubic Bezier with 0.06 and 0.1 control values. Gaussian contributions have a half-radius standard deviation and four-cell noise groups. The renderer rounds additions to integers, saturates at 255, multiplies normalized density by max(1, 10 × smokeDensity) and integrates exponential transmittance. It samples up to 16 additional cells toward the light for self-shadowing. Lighting uses ambient 0.78, direct 1.1, albedo 0.9 and Henyey–Greenstein asymmetry 0.4. Native particle tints are encoded for an 8-bit color path.

## Bedrock limits

Java populates four 96³ volumes across 24, 48, 96 and 192 blocks. Its screen pass raymarch uses depth, lightmap RGB, cascaded occupancy, fog, fire transmittance and depth-aware upsampling. The native trial builds a sparse 3D field on the client level tick. Starting voxel spacing equals 0.25 times the square root of the Java downsample factor. The field can coarsen to two blocks to cap work and retain coverage. A maximum of 4,096 occupied samples is drawn back-to-front with interpolated positions, depth-tested quads and sixteen optical-depth profiles. The fallback selects evenly distributed puffs when the field still exceeds its bounded work. It approximates bright light selection with Bedrock brightness, uses nearest samples for shadow rays, and cannot supply Java's screen-space reconstruction, directional lightmap, offscreen fire blending or a projected terrain shadow.

The original 128 × 128 profile atlas lives under packs/PhysicsPro/textures/fpp/volumetric.png. The create-only generator is tools/volumetric_sprites.py. No third-party shaders or textures are bundled.

## Checks

The original smoke test and new volumetric test passed MSVC C++20 /O2 /W4 /WX /fp:strict. Patched temporary source passed syntax checking against the pinned 26.60.14 client SDK. Atlas checks verified all sixteen progressively stronger profiles and transparent tile borders. Both temporary exporter variants included the matching texture and passed ZIP verification.

The standalone field preparation took 0.076 ms on average over 100 iterations for 80 clustered puffs and 169 occupied samples. One stress trial with 6,000 dispersed puffs reached the 4,096-sample cap in 1.63 ms. These timings exclude the simulation, world reads, sorting, submission and GPU cost.

For visual QA, compare enclosed and exposed fires, smokeVolumeFire 0 and 1, smokeVolumeShadowStrength 0 and 1, density 0 and 0.9, quality 0 and 4, and a low ceiling. Look for grid shimmer, bright edges, sorting artifacts, camera-inside transitions, persistent stock smoke and clipping near terrain in stock and Bliss. Level-exit counters report peak cells, peak spacing, coarsening and compact fallback usage. Counters alone cannot confirm visual quality.
