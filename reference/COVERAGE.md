# Physics Pro coverage

The reference is v190b (3.2.8) for Fabric and Forge 26.4. See the [module inventory](MODULES.md), [class list](CLASSES.tsv), [default settings and resets](DEFAULTS.md), [machine-readable defaults](defaults.json) and [test evidence](NOTES.md). The manifest and class lists describe available code. Runtime compatibility gates may disable individual features.

The Fabric 26.4 Modrinth profile contained the exact supplied Fabric JAR at first inspection. Its config, resourcepacks and shaderpacks directories were empty then. The inventory records static defaults before any quick setup or user configuration. A separate [Fabric reference session](FABRIC-RUN.md) showed angled rain, changes to the sky and precipitation during thunder, snowflakes and rounded snow terrain. These are Java observations only.

## Status key

**Partial** means native logic or an integration exists. **Pending** means the behavior has no native implementation here. **Environment** covers Java integrations requiring a Bedrock equivalent or explicit exclusion. See the [Bedrock test run](BEDROCK-RUN.md) for observed behavior. Multiplayer verification remains open.

## Snow, weather and wind

| Feature | Current status | Required check |
|---|---|---|
| Clear, rain and thunder | Partial | Wave clock reads the Bedrock dimension. Compare clear, partial rain, full rain, thunder and clearing transitions. |
| Local weather particle density | Partial | Exposed radius-six columns, heightmap and gates implemented. Bedrock uses a separate supplemental cap. |
| Rain | Partial | Native drops with crosswind. Compare slant, speed, streak orientation, fade, shelter and rain impacts. |
| Snowfall | Partial | Native flakes with precipitation and rain checks. Compare cold-biome and height thresholds, drift, fade, shelter and ground contact. |
| Desert storms | Partial | Native dust during rain. Compare dry biomes, opacity and wind. |
| Storm intensity | Partial | Count and wind respond to lightning levels. The traced client consumes world weather. No independent storm scheduler established. |
| Wind field | Partial | Seeded Perlin noise, 50 ms time step, heading, direction cache and portable query. Compare seed, altitude, shelter and block changes. |
| Wind sound | Partial | Gain and pitch data use distance to an opening, speed and weather. Playback still open. No Java recordings bundled. |
| Snow surface | Partial | Layer height from Bedrock visual bounds, full snow and powder snow. Check top surface and rounded and cube modes. |
| Snow contouring | Partial | Signed-distance edits at both resolutions. Chunk interpolation, dual contouring, detail, thickness, smooth shading and lighting remain open. |
| Snow interaction | Partial | Nearest six actors, range setting 48 and client density snapshots. Visible tracks and restoration still need testing. |
| Snow environment | Pending | Snowy grass, camera clipping, occlusion, chunk unload and reload, shadows and shader variants. |
| Snow settings | Partial | Native snow.json contains enable switches, quality, distance and count. Compare initial snowLOD 4 with reset value 1. Capture generated user settings separately. |

## Water and liquids

| Feature | Current status | Required check |
|---|---|---|
| Classic waves | Partial | Sampling, weather smoothing and depth attenuation are implemented. Compare layer weighting, anchors, mixed biomes, holes, flowing water and underwater contact. |
| Boat motion | Partial | Sampled vertical motion, roll, pitch and airborne state feed the pose API. Visual vanilla transforms, rider offsets and camera synchronization remain open. |
| Boat wakes and impacts | Partial | Client uses native splashes. Check boat and chest boat, custom types, recovery, duplicate effects and rendered direction. |
| Actor entry | Partial | Consecutive water contact samples and radial bursts. Resurfacing, custom audio, depth and replay motion remain open. |
| Ocean mesh and picking | Partial | Classic surface, picking, immersion and hull masking checked on the test coast with Bliss 3LR. Additional shader adapters and stacked surfaces remain open. |
| Ripples and foam | Partial | [Three-layer simulation](RIPPLE-LAYERS.md) tested offscreen. Client reports rain, boat and explosion signals. Verify final layer transitions and foam in game. |
| FFT ocean and tessellation | Partial | [Four cascades](FFT-GPU.md) and [local subdivision](OCEAN-SUBDIVISION.md) tested with Bliss 3LR. Investigate transient seams and measure GPU cost. |
| Compute liquids | Pending | Particle limits, viscosity, friction, shrink time, overlap with ocean, sound and performance. |

## Rigid bodies, interactions and effects

| Feature | Current status | Required check |
|---|---|---|
| Object world | Pending | Gravity, buoyancy, custom dimensions, solver steps, collisions, sleep, object limits, playback and threading. |
| Blocks | Pending | Fractured mode, shapes, crack particles, break particles, server fragments, tint, texture sampling and per-block rules. |
| Structures | Pending | Server collapse, drop rules, speed, cap, chain reactions, chunk safety and synchronization. |
| Explosions | Partial | Underwater spray and ripple events tested. Terrain impulses, debris, falling blocks and other fluid effects remain open. |
| Grab hand and physical interaction | Pending | Selection, force, release and cancellation. |
| Mobs and ragdolls | Pending | Ragdoll mode, model parts, skeleton joints, break force, hit effects, lifetime and cap. |
| Items and projectiles | Pending | Ground item rotation, item break, snowball, egg and pearl model, shade and impact modes. |
| Sprint debris | Partial | Native terrain emitter, camera range and block sampling. Compare original launch, brightness, material, collision and duplicate particles. |
| Eating, breaking and sprite particles | Pending | Item sprites, break triggers, block effects, particle sheets and lifecycle. |
| Cloth and ropes | Pending | Verlet constraints, capes, elytra, armor, banners, leashes, fishing rod and custom cloth definitions. |
| Vegetation and dynamic blocks | Pending | Vines, kelp, chains, lanterns, grasses, trapdoors, block mappings, collisions and wind. |
| Smoke and fire | Pending | Pixelated and volumetric modes, fire, campfires, blaze and mob flames, embers, lighting, opacity, shadows, limits and Nether behavior. |
| Animations and audio | Pending | Curve definitions, custom particles, impact audio, sound settings, liquid and splash effects. |
| GUI physics and settings | Partial | Native configuration files exist. Quick setup, custom profiles, ModMenuBE, GUI dynamics, keybinds and debug overlays remain open. |

## Platform and compatibility

| Feature | Current status | Required check |
|---|---|---|
| Client and dedicated server | Partial | Separate DLLs, manifests and archive checks. Server exposes registration, wave and wind sampling. Verify loader, disable, re-enable and mixed clients. |
| Boat extensions | Partial | C registration, sampling and pose tables. Test actual custom renderer and unloading around world changes. |
| Shaders | Environment | No shader replacement is shipped. Compare stock graphics, each actual shader pack and rendering mode, rain, snow, water, transparency, lighting and shadows. |
| Java graphics integrations | Environment | Iris, OptiFine, Sodium, Voxy, culling and accelerated rendering mixins need equivalent Bedrock behavior checks. |
| Other Java integrations | Environment | Fabric and Forge hooks, Flashback, Vivecraft, entity models, lighting extensions and compatibility guards require individual applicability decisions. |
| Libraries and utilities | Environment | Java PhysX bindings, JBox2D, shader parsing, renderer math and native helpers are inventory entries. Do not bundle loader-specific code or assets. |

## Rebuild evidence

Run `tools/Inventory.ps1` with the original JAR directory and path to JDK 27 javap. Run `tests/reference.ps1` with the same arguments for the pinned digests and selected formula checks. Neither script launches Minecraft or executes the mod. Per-object overrides, quick setup and profiles remain separate from the static inventory.
