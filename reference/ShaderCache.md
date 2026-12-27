# Offline shader cache

[shader_cache.py](../tools/shader_cache.py) prepares a separate shader ZIP under `build/shader-cache/` in this checkout. The CLI only reads the selected input pack and optional foam JAR. It does not install, select or reload shaders. It does not alter Arke, launch the game, run the supplied JAR or contact a network service. Keep generated archives private.

## Use

Run from the project root with Python 3.12. Inspect the JSON report before using an output.

```powershell
python -B tools/shader_cache.py "C:/local/Bliss.zip" --origin 608 -3552
python -B tools/shader_cache.py "C:/local/Bliss-3LR.zip" --mode fft --origin 608 -3552 --resolution 128 --heading 122 --ripple-size 512 --wind --liquid filtered --debris --sky
```

The filenames above are examples. The [profile detector](../tools/shader_profile.py) matches source fingerprints. Only the known unmodified Bliss 2.1.2 and Bliss 2.1.2 3LR shader trees qualify. The adapter reads the Overworld water program. The default is Classic with depth and hull, full detail and origin (0, 0). Use the same wave origin as the native client.

| Report status | Meaning |
| --- | --- |
| `created` | The adapter prepared a new validated local ZIP. |
| `hit` | The cache reused a matching verified ZIP. |
| `fallback` | The reported path is the input ZIP. No adapter or cache write occurred. |

For unsupported, mixed, already adapted or API-only packs the status is `fallback`. A Complementary marker or Java ocean call cannot supply an Arke implementation. Plain Bliss requests for the extended 3LR stages also fall back. Invalid settings on an eligible input, unsafe archives, invalid CRCs and failed exporters produce errors. A caller should keep its previous selection on any error. `effect_support` is always `unverified`. Neither the ZIP nor the report establishes in-game rendering, performance or support for stock or Vibrant Visuals.

## Options

- Classic accepts `--detail` from 0 to 1. On 3LR, FFT accepts a side of 64, 128 or 256 and a finite heading in degrees. The default side is 128 and heading is 122°.
- On 3LR, `--ripple-size` of 256, 512, 1024 or 2048 includes the three-layer relay. Wind requires FFT and a ripple receiver. Both require the corresponding native signal path and resource pack.
- On 3LR, `--liquid raw` or `--liquid filtered` uses the existing liquid exporter. Only filtered liquid accepts a custom `--radius` from 0.025 to 0.25. The default is 0.075. `--debris` adds the triangle decoder. `--sky` applies the existing guarded cloud fix. No debug overlay is added.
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
