# Boat interiors · ID 05

[HullMask.h](../src/client/HullMask.h) provides the Java exclusion geometry and immersion test. [HullMask.cpp](../src/client/HullMask.cpp) offers an opt-in depth-only submission for a verified render phase. No hooks are registered. The helper is disabled by default, with no changes to the installed game, shader pack, collision, passengers or server state. The draw phase and actual Bliss output remain unverified.

## Reference measurements

The user’s Java 26.4 client in the Modrinth 26.4-0.20.1 profile supplies the hull geometry. Both supplied v190b loaders consume the mask as described in [RIDER.md](RIDER.md).

- `BoatModel.createWaterPatch` defines a 28 × 16 × 3 volume in sixteenths of a block. After its local transform and `AbstractBoatRenderer.submit` rotations and mirror, it spans ±0.5 across and ±0.875 along the boat. Its base is the pivot at boat Y + 0.375. Its top is another 0.1875 above the pivot before tilt.
- `BoatRenderer.submitTypeAdditions` draws this volume with the hull transform if `BoatRenderState.isUnderWater` is false. Hull and mask must share the same interpolated yaw, heave, pitch and roll. The helper accepts the existing tilt matrix. Java hurt and bubble wobble are only covered if the caller has also incorporated those rotations around the same pivot. Rafts are outside this test.
- `AbstractBoat.isUnderWater()` covers both submerged statuses. In `AbstractBoat.isUnderwater()`, the test uses the simulation AABB before visual heave. Visit X and Z from floor(min) to ceil(max) exclusive, and Y from floor(maxY) to ceil(maxY + 0.001) exclusive. A water cell counts if float(y) + fluid height, added as floats, is strictly above the double threshold maxY + 0.001. Both source and flowing water suppress the mask.
- The physics mod binds the level's water-mask color texture with nearest sampling. Its water shaders discard a water fragment when its device depth is less than or equal to the sampled mask red value. This comparison depends on Java's depth convention and separate target. Writing the ordinary scene depth can also affect later effects, including unrelated translucent objects.

## Integration constraints

1. For an ordinary boat or chest boat use `physics_pro::hull_mask::underWater({minX,minZ,maxX,maxZ,maxY}, sample)` from simulation-safe data. The callback returns an optional local water height in [0,1], zero for dry cells, or no value for unknown cells. A known submerged cell suffices. Otherwise, incomplete data returns no result. Skip the draw on an unknown result. A safety limit of four cells per horizontal axis and two vertically bounds the reads. This limit is specific to this helper. Avoid render-thread level reads. `Actor::isInWater()` alone also includes floating boats.
2. Prepare a patch only in a confirmed camera-relative main-view hull draw with a valid pose. The `anchor` here is the pivot from BoatRender.cpp **after** adding heave and 0.375. Use the same matrix from this draw, with identity for a level hull. The helper bakes it into the vertices exactly once.

```cpp
auto patch = physics_pro::hull_mask::makePatch(
    {anchor.x, anchor.y, anchor.z}, rot.y, submerged,
    std::span<float const, 16>{glm::value_ptr(transform), 16});
```

3. Retain only successful patches for the current frame and view. Clear them on skipped frames, view changes, unload and disable. Do not cache actor, screen or renderer pointers. Reject a different camera, panorama, overlay, shadow, UI or map pass. No world scan is needed.
4. Once a supported phase is confirmed **after opaque entities and before water**, submit the span once on the render thread with the original identity world matrix. Calling `submit(screen, patches)` returns `Result::Disabled`. Explicitly passing `Pass::AfterOpaqueBeforeWater` declares that the caller has verified this placement. The helper cannot infer view or pass order from a screen alone. Never call it from an arbitrary per-actor draw.
5. The helper verifies named materials, a position-only vertex layout, color writes off, depth testing and writing on, and no stencil test or blending. The installed vanilla `materials/common.json` registers `shadows.material` and `particles.material`. `water_hole` disables color writes. `shadow_front` uses the same vertex layout with depth writes off and stencil on. `particles_opaque` retains default depth state. These comparisons avoid hardcoded values for unnamed SDK enums. The helper uses a private tessellator, 36 position vertices per boat and one supported untextured `MeshHelpers::renderMeshImmediately` call per batch. `Submitted` only indicates the call returned.

## Remaining blocker

Pinned LL 26.60.14 exposes `ActorRenderDispatcher::_getRenderer(Actor&)`, `ActorRenderer::mHasWaterHole`, `LevelRendererCamera::mWaterHoleActorQueue` and the virtual `ActorRenderer::renderWaterHole(BaseActorRenderContext&, ActorRenderData&)`. Both the dispatcher's water-hole method and the generated `ActorRenderer::$renderWaterHole` are MCNAPI. The queue provides no mask texture. No supported draw callback between opaque actors and water was identified in the inspected render graph or LL render events. `RenderGraph::preRenderUpdate` is too early. No inferred virtual slot, queue edits or suppression of the original water hole are used.

In the inspected Arke 0.1.9 setup, the active Bliss 3LR derivative `FPP-Classic-16.zip` reserves a 2 × 1 `colortex22` for clock state. Its world0 water fragment entry, shared all_translucent fragment and shader properties contain no explicit water-hole or water-mask input. No supported binding for a separate moving mask texture was identified. An additional depth draw cannot restore water already omitted by a stationary stock mask. Arke could also replace the material state. Keep this path disabled until runtime evidence supports it.

## Checks

The standalone [hullmask.cpp](../tests/hullmask.cpp) passed clang-cl C++20 /O2 /W4 /WX. It checks the immersion threshold, flowing water, missing data, negative coordinates, invalid extents, orientation, all twelve outward triangles, closed edges, volume, 721 tilted headings and invalid transforms. The client source passed a separate /Zs syntax check with the pinned LL client headers and LL_PLAT_C defined. Neither check exercises a GPU.

For later isolated QA compare disabled and enabled draws in stock graphics and Bliss, using ordinary and chest boats with passengers, a nearby second boat, different headings, wave peaks and troughs, underwater views and a submerged hull. Inspect for water remaining inside the hull, gaps beyond it, missing riders, white geometry, depth halos, particle loss and a second stationary cutout. Any such regression rules out enabling the draw.

The dev.20b client probe on 27 December 2026 found a working native callback for the regular boat. The pinned MSVC layout report places ActorRenderer::renderWaterHole at slot 6 with no this-adjustment. In the isolated world the original method received an identity parent matrix, the current frame alpha and a camera-relative hull draw position. The first 989 calls were boat draws. The chest boat requires separate verification. Prefer transforming this dedicated native draw over issuing a synthetic mesh in the opaque pass.

At 02:05 UTC dev.21 recorded 5,899 transformed mask draws for each of the regular and chest boats, using distinct native renderer methods. The original water-hole geometry follows the hull pose. On dev.22 the optional extra volume passed its material guards and submitted but did not eliminate reflections across the boat floor in Bliss 3LR. It stays disabled. The native transform alone is not a complete shader solution.

## Bliss 3LR

Export 23j adds an optional visible-entity mask. Arke resolves the wood-specific boat names, so the mapping includes both generic and variant IDs. The entity pass stores the hull flag, camera-relative height and distance in RGBA16F. The Overworld water pass checks these at the same screen coordinate before shading. A downward ray close to the hull accounts for both seated and rear cameras. The travel bound and angle check limit the effect on foreground water. Underwater views bypass it. This is a screen-space approximation of the Java volume and may still reveal a shallow submerged boat from above.

During a storm, 23h still showed reflections on the regular boat floor. 23i improved the seated view, but left water visible between the rear camera and the floor. With 23j the observed regular and chest boat floors stayed visible from above and in first person, including after a camera switch. This test used the two oak boats only. Other variants, submerged hulls and custom boats require separate checks.
