# Fire and embers

Use the Fire tab in ModMenuBE and restart Minecraft after editing. The local effects resource pack supplies the flame atlas. These visuals leave fire spread, damage, block states and server behavior unchanged.

## Defaults

The optional `fire.json` file accepts missing keys. The values below match the supplied Fabric 26.4 profile. Particle budgets and brightness have additional Bedrock constraints.

| Key | Initial value | Meaning |
|---|---|---|
| fireVfx | true | Local flames on ordinary and soul fire |
| mobFireVfx | true | Flames on burning actor bounds |
| firePhysicsRigidBodiesV2 | true | Flames on burning debris while block flames are enabled |
| fireSmokeParticles | false | Extra smoke puffs when regular smoke simulation is inactive |
| fireParticleAmount | 0.6 | Block rate multiplier, 0–4 |
| mobFireParticleAmount | 2.4 | Actor and debris rate multiplier, 0–8 |
| fireParticleLimit | 100000 | Requested limit, 1–250000. Local simulation caps at 4096 |
| fireParticleScale | 1 | Size multiplier, 0.25–4 |
| fireOpacityPower | 1 | Flame opacity exponent, 0.05–4 |
| fireEmissionPower | 3 | Brightness, 0–8. This does not add light sources to the world |
| smokeEmberParticlesAmount | 1 | Additional embers from volumetric fire smoke, 0–3 |

## Java reference

Compared both supplied v190b 26.4 JARs. FireParticleSimulation, FireParticleRenderer, FireParticlePool, EmberParticle and the flame, spark, particle and composite shaders matched byte for byte. ConfigClient persists the Java field firePhysicsRigidBodies under the key firePhysicsRigidBodiesV2. SmokeSettingsScreen supplies the slider ranges.

[Fire.h](../src/Fire.h) tracks separate fractional budgets for short flames, long flames, sparks and slow embers. A new upward face starts with rounded counts scaled from 16, 16, 3 and 1. Continued emission uses 20, 20, 4 and 1.2 per simulation second, multiplied by the block amount. The ongoing face limits are 43, 43, 12 and 6. Actor budgets use 4, 3, 0.8 and 0.25 per simulated cube per second. A fixed game tick supplies two 25 ms intervals at the 1.69 effect speed. Each scaled interval stays below the Java 50 ms ceiling.

The simulation uses seeded flame flow, convection, outward motion beneath a ceiling, age-based color variation, separate spark and slow ember drag and turbulence, and smooth age-based opacity ramps. Sparks retire on solid cells. Ember drift uses buoyancy, a seeded curl field and axis-specific damping. Smoke settings control activation range and whether volumetric embers are eligible in the Nether. Ordinary fire effects can run with smoke disabled.

## Bedrock approximations

- [FireClient.cpp](../src/client/FireClient.cpp) consumes the existing smoke source list and snapshots the level, subclient, model, texture and particle rows for drawing. The 256-source bound and the 4096-particle cap limit CPU work. Dense groups can reach those limits. Campfires feed the smoke simulation separately.
- Supported fire emits upwards. Unsupported fire emits from each flammable wall or ceiling facing the cell, with an independent budget per face. A full top collision surface or flammable block below takes precedence. The client hides the stock mesh only while custom flames cover the block.
- Burning mobs emit from their animated body parts. A stack of thin, rotated cubes at a joint shares the limb's emission budget. When the pose is unavailable, fire follows the mob's bounds. Debris uses the moving fragment's bounds. Bedrock blends the flames over the scene. A mob keeps the stock flame effect until a full custom draw succeeds. Replacement is scoped to that mob and level, expires after two simulation ticks and never changes burn damage or player fire. Shader brightness differs from Java's additive rendering.
- Both smoke modes roll for an ember at each fire smoke emission using 0.35 times the configured amount. Sheltered volumetric fire-style puffs also roll at 0.05 times the amount per simulation step. Embers use at most one quarter of the local particle budget, capped at 512. Exact swept collision tests remain open. Extra smoke uses local puffs when the smoke simulation is inactive. Java's fire mixin routes stock smoke.
- The [original atlas generator](../tools/fire_sprites.py) creates 64 looping masks and three small effect masks in a 256 × 288 PNG. The client draws sorted full-bright sprites through the existing atlas pass. The brightness curve, opacity, soul tint and mask animation approximate the shader output. There is no separate HDR target, dynamic light, motion texture or depth-fade pass.

## Checks

[Standalone tests](../tests/fire.cpp) cover warm starts, continued rates, actor and body gates, soul tint, interpolation, flow, collision, smoke, ember drift and the bounded particle total. [Menu tests](../tests/physics-menu.cpp) cover sparse saves, unknown keys and invalid limits. The generator produced an identical second atlas with 64 distinct flame frames, three effect masks and clear borders.

In a disposable client world, compare regular and soul fire, smoke Off versus Volumetric, sheltered sparks, a moving burning mob and extinguished debris. Check through a dimension change. Level-exit counters distinguish source ticks, spawns, draw submissions, missing resources and errors. Draw submissions alone do not verify the visible result.
