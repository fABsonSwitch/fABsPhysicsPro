# ID 07 · Client entity heave

[EntityWater.h](../src/EntityWater.h) stores ordinary actors’ simulated motion for render and camera readers. It uses [Waterline.h](../src/Waterline.h) for contact results, motion, interpolation and culling. It does not query a live level, hook a renderer, move an actor or write collision boxes.

## Java 26.4 v190b evidence

The supplied Fabric and Forge archives agree on the following paths. The normalized disassembly matched for the ocean MixinEntity, MixinCamera, MixinEntityRenderDispatcher, MixinEntityRenderer, OceanRenderState and ProxyOceanLayer classes.

- At tick tail, `MixinEntity.physicsmod$updateOceanTransformations` runs with ocean physics enabled in a client level. `OceanWorld.computeYOffset(level,entity)` samples the actor’s own X/Y/Z. This includes swimmers, airborne actors above troughs, spectators and passengers. Neither the submerged flag nor the stricter movement-ripple checks gate the heave. A nonboat gets vertical displacement only.
- `ProxyOceanLayer.calculateYOffset` requires an anchor, valid texture, ocean column and absolute Y distance at most half the ocean height. Signed depth/height checks can zero texture taps. Warp reduces the displacement farther from the layer. Across layers, `OceanWorld.calculateYOffset` keeps the largest absolute result and the first on a tie. Out of range gives a zero target. A valid actor still integrates motion toward zero.
- Both defaults have `oceanStickyEntities` off. When active, velocity still updates before the raw target replaces the integrated offset. Airborne state clears. Turning sticky off retains that velocity. `waterline::EntityMotion::tick` already implements this behavior.
- The getters for current and old offsets recurse through the mount chain. A rider inherits the root heave. The visual draw and aligned camera use linear interpolation. The render culling box uses the current offset. `MixinScreen` suppresses interpolated displacement during `extractRenderStateWithTooltipAndSubtitles`. This is a UI preview scope. Camera alignment defers to a separate external ship camera where present.
- The optional block pick uses the direct vehicle position or actor body and a raw wave sample. Keep that separate from this smoothed visual state. See [waterline details](WATERLINE.md).

## Suggested integration

1. A single tick writer owns `physics_pro::waterline::EntityWater<256> actors`. Call `actors.begin(dimensionToken, sticky)` once per client tick. Use a nonzero session or dimension token, clear on unload or disable, and keep boat hulls on BoatWater. One writer must also own `clear()`.
2. Observe the camera actor and its nonboat mounts first. Then visit visible or nearby same-dimension actors using the existing actor list. Supply a valid runtime ID and feet position. Combine available layers with `Result::add` after `sampleLayer` using the matching wave clock, anchor, original column and mask. Reuse the camera snapshot. Its current eight-block query radius limits coverage. Do not probe the level from a draw thread.
3. Call `actors.observe(id, result)` once per ordinary actor. A known dry `Result{}` decays existing motion. Omit an unloaded actor or unknown sample to drop it at `actors.finish()`. The first accepted observation wins. New zero targets consume no slot. Once full, additional actors fall back to their original draw. For out-of-range motion only, a tail below float epsilon in previous offset, current offset and velocity releases its slot. These are bounded Bedrock implementation choices.
4. After `finish()`, `actors.read(dimensionToken, rootId)` returns an optional value copy from a complete tick. Resolve the root with a bounded, cycle-safe traversal of `Actor::getVehicle()`. Reject invalid or cross-world roots. A boat root uses the existing pose path alone. Preserve each passenger’s own simulation for dismounts.
5. In the normal world pass, restrict per-actor draw fallback to frames with `displaced()`. Add `frame->heave.interpolated(alpha)` once to the private draw position. Add the same interpolated shift to the aligned camera once before fog. Suppress it for UI, map previews, separate ship-camera handling and raw pick calculations. If supported, apply `frame->heave.cullingOffset()` to a temporary render-only bounds copy. Preserve server motion, damage bounds and client prediction.

## Verification

[Portable tests](../tests/entity-water.cpp) and the existing waterline suite passed with clang-cl C++20, /W4 /WX /O2 /fp:strict. Tests cover sampled dry troughs, submerged actors, camera interpolation, sticky transitions, missing observations, limits, cross-world reuse and concurrent publication. The default table occupied 20,520 bytes. A synthetic run of 400 ticks with 256 descending-ID updates and 256 reads each took 13.37 ms total, excluding wave sampling, actor enumeration and rendering.

Additional checks include a remote swimmer, floating items, a mob over a trough, mount and dismount, UI preview, shoreline exit and camera transitions through water. Confirm ordinary boat passengers keep their existing tilt and receive exactly one heave.

## Client observations

At 02:08–02:09 UTC on 27 December 2026, a dev.22 diagnostic alternated the direct-follow setting every 300 simulation ticks. A fixed spectator at Y 61.31 in a thunderstorm had 146 direct-follow readings within 0.000002 blocks of the reference displacement. In 119 default readings the largest difference from the direct sample was 0.155108 blocks. The camera and third-person actor were visible during entry. A seam crossing the waterline remains under investigation. The client currently samples the camera-local mask within eight blocks of its centre and publishes up to 256 active entries. Distant entities and independent remote players require more work.

### Local swimmer, 27 December 2026

The Fabric 26.4 reference with Bliss showed white spray and blue particles at shallow entry. A fall from Y 74.5 took the camera below the surface. The high impact frame was missed. In earlier Bedrock first-person drops the shallow descent reached Y 62.43 at −0.30 blocks per tick and the high descent Y 62.50 at −1.33. Surface follow was also exercised on five local transitions with 40 requested drops in the rowing check.

At 05:01 and 05:04 UTC a private dev.42 input probe held forward and sprint underwater, then jumped and released. It never assigned a swim pose or wrote velocity. Both stock and Bliss 3LR showed a horizontal stroke and return to upright. Under Bliss, swimming was true at ticks 20–55, wet was false at 60 and true again at 65. Travel was 7.97 blocks. This verifies local motion and water transitions. It does not establish identical particle counts, remote camera behaviour or seamless refraction.
