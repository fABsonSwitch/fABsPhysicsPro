# Advanced water library

On Windows with Arke 0.1.9, the client can select an adapted shader on startup. This is optional. A fresh installation leaves Arke alone until a local library is installed.

1. Close Minecraft. From this checkout, prepare a new library with Python 3.12 or newer. The input folder contains your own shader packs. The optional local v190b JAR supplies textured foam.
2. Place the generated `water-library` folder inside `mods/fABsPhysicsPro` next to the matching DLL. Keep the original ZIPs in Arke's shaderpacks folder.
3. Select an original shader in Arke. On the next launch the client matches its file contents and selects `fABsPhysicsPro-Water.zip`. This single managed entry is reused. Changes to the selected original require a restart.
4. To return to the original, set `enabled` to `false` in `water-library/index.json` and restart with the mod installed. Before uninstalling, check the original is selected.

```powershell
python -B tools/prepare_water.py "C:/local/arke/shaderpacks" "C:/local/water-library" --foam-jar "C:/local/physics-mod-pro-v190b.jar"
```

The library stores private exports and an index keyed by SHA-256. Rebuild it after updating Physics Pro or replacing shader files. Unknown sources stay unmodified. The client checks the selected original, generated data and existing managed entry before switching. Keep `water-selection.json` with the mod to identify the original. The managed entry uses its own Arke settings. Do not distribute generated packs.

The native startup test used Bliss 3LR. Check each other profile in game. See [foam coverage measurements](FftCoverage.md) for the offscreen comparison.

## Offline shader cache

[shader_cache.py](../tools/shader_cache.py) prepares a separate shader ZIP under `build/shader-cache/` in this checkout. The CLI only reads the selected input pack and optional foam JAR. It does not install, select or reload shaders. It does not alter Arke, launch the game, run the supplied JAR or contact a network service. Keep generated archives private.

## Use

Run from the project root with Python 3.12. Inspect the JSON report before using an output.

```powershell
python -B tools/shader_cache.py "C:/local/Photon.zip" --origin 608 -3552
python -B tools/shader_cache.py "C:/local/Photon.zip" --mode fft --origin 608 -3552 --foam-jar "C:/local/v190b.jar"
python -B tools/shader_cache.py "C:/local/Bliss.zip" --origin 608 -3552
python -B tools/shader_cache.py "C:/local/Bliss-3LR.zip" --mode fft --origin 608 -3552 --resolution 128 --heading 122 --ripple-size 512 --wind --liquid filtered --debris --sky
```

The filenames above are examples. The [profile detector](../tools/shader_profile.py) matches source fingerprints. Known unmodified Bliss 2.1.2, Photon 1.4, [MakeUp Ultra Fast 9.6b](MakeUp.md), [Spooklementary 2.0.4](Spooklementary.md) and [Complementary Reimagined and Unbound r5.10.1](Complementary.md) trees qualify. The Bliss and Photon profiles include the tested 3LR layouts. All default to Classic waves with depth, full detail and origin (0, 0). Bliss also masks boat interiors. Use the same wave origin as the native client.

| Report status | Meaning |
| --- | --- |
| `created` | The adapter prepared a new validated local ZIP. |
| `hit` | The cache reused a matching verified ZIP. |
| `fallback` | The reported path is the input ZIP. No adapter or cache write occurred. |

For unsupported, mixed, already adapted or API-only packs the status is `fallback`. A Complementary marker or Java ocean call cannot supply an Arke implementation. Ripple relay, camera wind, liquid filtering, debris decoding and sky correction require the matching Bliss 3LR layout. Invalid settings on an eligible input, unsafe archives, invalid CRCs and failed exporters produce errors. A caller should keep its previous selection on any error. `effect_support` is always `unverified`. Neither the ZIP nor the report establishes in-game rendering, performance or support for stock or Vibrant Visuals.

## Advanced water

Use `--mode fft` on any verified source layout above for four wave cascades with horizontal and vertical displacement, filtered normals and a persistent crest field. Include `--foam-jar` to draw textured whitecaps. Without that input the exporter omits the final foam material. Classic remains the default. The cache operates on local copies, with one shared interface for all profiles. It does not intercept shader selection in Arke.

Choose 64, 128 or 256 cells per side. The default cache setting is 128 with heading 122°. Match the exported origin, resolution and heading with native wave sampling. Full ripple and wind coupling remain specific to Bliss 3LR. Test each installed layout in Arke before relying on shadow placement, visible foam, boat alignment or depth transfer.

[The profile test](../tests/test_advanced_profiles.py) checks the archive, validates cache reuse and can compile the complete water and clock programs with an offscreen OpenGL driver. Standalone Bliss tests supply legacy syntax aliases only to the driver. No shader pack or texture is distributed here.

## Complementary r5.10.1

Reimagined and Unbound share the Classic adapter. The cache matches the complete source tree before using the existing Physics Ocean V3 calls. A family name or a V3 marker alone is insufficient. Complementary provides shoreline foam. The FFT adapter supplies crest foam through the V3 result. Hull masking and ripple relay remain unavailable.

## MakeUp and Spooklementary

Both use Classic water with the deferred7 clock. On tagged water the replacement skips the built-in wave sampler in MakeUp and the wave and parallax work in Spooklementary. The exporter preserves the original shader files for other passes. Both also support FFT with optional crest foam. They have no ripple relay or hull masking.

## Photon 1.4

The [Photon exporter](../tools/export_photon.py) uses private copies of the Overworld water stages. It preserves the shared translucent programs, distant terrain, entity and hand sources. It runs the wave clock in deferred7 and uses the Classic v2 depth channel. Keep Photon water waves enabled for matching normals and refraction. FFT adds crest foam when the local texture is provided. Hull masking, ripples and the extended Bliss passes are unavailable here. Requests for unsupported stages fall back to the source pack.

## Options

- Classic accepts `--detail` from 0 to 1. FFT accepts a side of 64, 128 or 256 and a finite heading in degrees. The default side is 128 and heading is 122°.
- On Bliss 3LR, `--ripple-size` of 256, 512, 1024 or 2048 includes the three-layer relay. Wind requires FFT and a ripple receiver. Both require the corresponding native signal path and resource pack.
- On Bliss 3LR, `--liquid raw` or `--liquid filtered` uses the existing liquid exporter. Only filtered liquid accepts a custom `--radius` from 0.025 to 0.25. The default is 0.075. `--debris` adds the triangle decoder. `--sky` applies the existing guarded cloud fix. No debug overlay is added.
- Optional `--foam-jar` reads the supplied v190b texture checked by the selected exporter. `--foam-amount` and `--foam-opacity` use the existing 0 to 2 range. Nondefault foam settings require the JAR. Generated packs can include that private texture. The cache stores no JAR.

## Cache integrity and limits

The SHA-256 key covers the full source archive bytes, optional full JAR bytes, normalized settings, adapter schema, project version from common.lua, exporter scripts, detector, cache code and shader helpers. Changing a texture or ZIP metadata invalidates the key. Renaming a file without changing its bytes reuses it. Version or helper changes cause conservative cache misses even when a particular output would be unaffected.

Each entry has an `adapted.zip` and a `manifest.json`. A hit checks the key inputs, output checksum, archive integrity, profile and exact ZIP comment including origin, mode and stage markers. These checks detect accidental damage. They do not authenticate a cache writable by another party. Use a trusted local checkout.

A new entry is built privately in a temporary directory, checked, then renamed into the cache. Changed inputs during a build abort publication. Invalid old entries remain untouched. The adapter tries up to 16 numbered locations per key, rejects links at cache locations and performs no automatic pruning. Archives are bounded to 64 MiB on disk, 128 MiB expanded, 32 MiB per member and 4096 entries. The detector applies its own source limits. Foam JARs are limited to 192 MiB. No runtime selection or frame-loop cache lookup is included.

## Verification

```powershell
python -B tests/test_shader_cache.py
python -B tests/test_shader_cache.py --bliss "C:/local/Bliss.zip" --bliss-3lr "C:/local/Bliss-3LR.zip" --foam-jar "C:/local/physics-mod-pro.jar"
```

The [tests](../tests/test_shader_cache.py) cover fallback, unsafe inputs and paths, unsupported combinations, key invalidation, stale and damaged entries, interrupted exports and source preservation. The portable cases use invented ZIP fixtures and a test-only exporter stub. Optional private cases invoke the real exporters on the supplied archives, check SHA-256 before and after and assert a second request avoids the exporter. These checks passed locally for both Classic layouts, Classic with layered ripples, sky correction and foam on 3LR, and FFT with layered ripples, wind, filtered liquid, debris, sky correction and foam on 3LR. No rendering was attempted.
