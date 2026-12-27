# ID 58 · Pixelated smoke trial

The client updates the smoke simulation on world ticks and renders the resulting sprites in the native world pass. The effects pack exporter includes the smoke atlas. Pixelated smoke advances in 25 ms steps at 0.55 times elapsed time. The renderer interpolates between the last two client tick samples, including the residual fraction of a smoke step at each endpoint. Volumetric smoke uses its own full-tick positions.

The original 128 × 128 atlas at `packs/PhysicsPro/textures/fpp/smoke.png` contains sixteen padded masks. To recreate it at a new path, use `python tools/smoke_sprites.py <new-file.png>`. Its alpha and grey values approximate the evolving mask and soot tint. There is no Java asset or copied shader in this pack. Rebuild the RP with the exporter before testing.

## Audited reference

Fabric v190b for 26.4 was the primary source. PixelSmokeAppearance, SmokeDomainPixelated, SmokeParticleDomain, SmokeParticle, SmokeSpriteWriter and the campfire and generic client particle mixins match the Forge class hashes. SmokeDomainVolumetric and MixinBlaze differ between loaders. The inherited force, damping, same-cell interaction and fire probability methods and the Blaze redirect matched in normalized disassembly. Fire spawning also references loader-dependent ember code. The [fire module](Fire.md) emits embers independently.

The optional client file `smoke.json` is read at start. Missing keys inherit the inspected Fabric settings. No automatic write occurs. To make fire and Blaze easy to spot in an isolated world, try the following temporary contrast test.

```json
{"smokeMode":"PIXELATED","smokeFire":1.65,"smokeBlaze":1,"smokeCampfire":2,"smokeColorRed":1,"smokeColorGreen":0.2,"smokeColorBlue":0.05}
```

| Setting | Default | Behavior |
|---|---|---|
| smokeMode, smokeInNether | PIXELATED, false | OFF or VOLUMETRIC leaves the native pixelated path inactive. |
| smokePhysicsRange, smokeParticleLimit | 100, 6000 | New spawns require strictly less than the range. Pixelated mode caps at 4096. |
| smokeFire, smokeCampfire, smokeBlaze, smokeOther | 0.3, 0.3, 0, 1 | Fire probability per step is min(1, 2/11 × amount/0.3). Other inputs use whole counts plus one fractional draw. |
| particleLifetimeSmoke, particleLifetimeVarianceSmoke | 60, 15 | Uniform positive variation, minimum 2 s, multiplied by 0.55 internally. |
| pixelSmokeDespawnTime, pixelSmokeDespawnTimeVariance | 0, 2.5 | Once exposed, remaining internal time is capped at max(1.1, sampled despawn × 0.55). |
| smokeDensity | 0.9 | Multiplies alpha. Per-channel light and dense colours use the Java smokeColorRed/Green/Blue and smokeDenseColorRed/Green/Blue keys, default 0.56 and 0.364. |

The client tick feeds a 0.55-speed accumulator with fixed 0.025 s steps. The Java turbulence and gravity clock advances by 0.005 s per step. Half-block neighborhoods contribute density, short-range radial forces and swirl. The velocity correction is clamped per component. The adapter reads real block collision boxes, uses up to four swept axis steps, applies weather wind with shelter and uses the local height query for open-air retirement. PixelSmokeAppearance supplies quantized width, fading and dispersion. The native pass uses sorted, camera-facing, lit translucent quads. It uses world coordinates for turbulence, while Java uses a movable local origin. Texture masks, lighting, interpolation and ordering are approximations. There is a work limit of 262,144 interaction pairs per step.

## Source acquisition and limits

- The Java FireSearcher indexes loaded fire blocks. Bedrock tracks ordinary and soul fire, and lit ordinary and soul campfires. It uses block edits, matching particle hints and a rolling 256-cell scan of a 17 × 17 × 9 region around the camera. It retains up to 512 known sources. Existing distant fires without events can be missed. Native chunk loading is never requested.
- MixinCampfireBlockEntity runs before the vanilla 11% roll. It calls SmokeHelper once per particle tick and cancels the stock tick when the configured amount is positive, enabled and in range, even when a fractional roll produces no puff. The emitter randomly samples the central half-block between 0.75 and 1.35 above its base. Blaze AI attempts two particles within its bounds. Ordinary smoke is excluded. MixinClientLevel lists large smoke and both campfire smoke types. Native Level particle events matching those types are candidates for smokeOther when separated from known managed sources. This proximity association is heuristic.
- Stock particles can coexist with the replacement. The client checks the source location and recent draw state before hiding a matching campfire or large smoke particle. Ordinary small smoke remains untouched. [Volumetric smoke](VolumetricSmoke.md) and [fire effects](Fire.md) share the source scan.
- Smoke uses the existing Atlas render pass. An inactive pass or missing texture can leave only vanilla particles. Level-exit diagnostics report source ticks, extra events, peak particles, submitted draws and quads, missing resources and errors. A successful submission does not prove visibility.

## Checks

The smoke regression passed MSVC C++20 /W4 /WX /fp:strict for settings, all four source categories, density, width, alpha, paired wind and still scenes, collision, lifetime and the full 4096 cap. The client module and temporary patched source copies passed isolated clang-cl syntax checks against the installed 26.60.14 client SDK. Atlas verification checked deterministic regeneration, transparent borders and decreasing coverage. Temporary patched RP exports with and without signals contained the correct atlas bytes.

For live validation, compare one sheltered and one exposed source, ordinary and soul fire, a lit and extinguished campfire, and a Blaze with smokeBlaze 0 then 1. Check Nether exclusion, the OFF mode, range exit, reset on world change, first-person and third-person camera motion, and both stock and Bliss rendering. The dev.123 client ran with Bliss 3LR. Ordinary fire and campfire produced 741 and 1,006 source ticks, 4,573 draws, 36,594 quads, one missing resource and zero reported errors. Vanilla smoke remained visible. Playback 0.4.4 replayed campfire events but the client reported 671 missing resources and zero smoke draws in the editor.
