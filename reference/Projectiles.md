# Projectiles, IDs 41–43

## Local input

Run `python -B tools/export_projectiles.py <v190b-26.4.jar> <new-private.bin>` alongside the two item export tools. Keep the resulting model data local. It contains the mod's geometry, normals, UVs and texture colors and must stay out of source, bundles and uploads. The exporter verifies the 15 requested entries against the supplied Fabric and Forge files, then creates a new binary exclusively. Both loaders produced identical 994,552-byte data in an isolated temporary directory. No private model files are needed to compile.

| Projectile | Whole triangles, voxel / round | Active fragments, voxel / round | Fragment triangles, voxel / round |
|---|---:|---:|---:|
| Snowball | 464 / 60 | 169 / 32 | 2,028 / 1,310 |
| Egg | 276 / 120 | 65 / 70 | 780 / 2,630 |
| Ender pearl | 360 / 192 | 99 / 23 | 1,188 / 900 |

One round pearl object contains only a line, so Java's empty-index check omits it. All three supplied textures are 16×16 with fully opaque pixels.

## What Java does

The supplied loaders use identical `MixinThrownItemRenderer`, `MixinSnowball`, `MixinEgg`, `MixinEnderpearl`, `RenderHelper`, `Mesh` and `PhysicsMod` class bytes. The relevant `PhysicsWorld` methods and `StarterClient` material parameters agree across loaders. The v190b defaults and installed Fabric profile select Voxel, Bounce, shading off for each projectile separately. The model numbers are 0 Voxel, 1 Round, 2 Classic. Impact numbers are 0 Shatter, 1 Bounce, 2 Disappear.

* `physicsmod$extendRenderState` passes the entity ID and age plus partial tick. `physicsmod$customRender` replaces the item model for Voxel and Round only. `RenderHelper.renderMesh` seeds Java Random by ID and postmultiplies X, Y, Z rotations of independent nextFloat × π, adding half the fractional age to Z in radians. Shading off uses an up normal. Positions are centered by `Mesh.calculateMeshOffsets` using the unrolled triangle vertices, counting the shared diagonal twice.
* On client removal, Classic bypasses all custom effects. Disappear bypasses the remnant while retaining the custom flight model. `PhysicsMod.addThrowableProjectile` uses nextDouble for the three rotations and adds half the integer age to Z. Flight and aftermath can therefore differ in orientation. It sets each body's final velocity to float(current − previous) × 10, overwriting earlier random linear velocities. There is no separate launch impulse. The item lifetime is max(animation duration, 3 + 3 × random) seconds by default, sampled per body. The default animation shrinks linearly over the final 0.5 seconds.
* Bounce creates a sphere of radius 0.14 regardless of visual dimensions. Java requests speculative CCD, a 360°/s spin cap and linear and angular damping 0.9. The throwable material uses static and dynamic friction 1 and restitution 0.75. Shatter calls `PhysicsWorld.addBlockParticle` with box colliders on both model types. Each body starts at the removal position plus its rotated mesh offset. Java handles this on removal with no entity or block hit callback requirement. The effects leave vanilla projectile behavior and server outcomes alone.

## C++ integration

Include `Projectiles.h` and use `physics_pro::projectiles`. Open the optional asset with a binary `std::ifstream` and pass it to `Library::read`. Failed loads preserve the previous library. Old remnants retain their assets. Keep stock flight on load failure, Classic, unsupported actors and failed draws.

1. Prepare a `Shot{Kind::Snowball, id, ticks, previous, position}` or select `Kind::Egg` or `Kind::Enderpearl`. Use the two actual client tick positions. `library.flight(shot, settings, partial, emit)` interpolates them and draws in world coordinates. No additional base translation is required.
2. On a genuine client-side removal, call `remnant.spawn(library, shot, settings, scene, unit)` once on a new `Remnant`. The generator supplies independent floats in [0,1). A false result calls for no custom aftermath. Do not treat ordinary culling, invalid snapshots or world switches as hits. Keep native egg hatching, pearl teleportation, damage, sound and impact particles intact.
3. Tick with `advance(.05, scene, dimension)` and render with `draw(partial, emit)`. Drop expired entries. The terrain provider must supply `visit(Bounds, callback)` with world-space boxes or planes and may implement `fluid(position)`. Unavailable terrain or invalid steps retire the effect. Spawn stores no scene reference.
4. Both callbacks receive `ragdoll::mesh::Triangle const&, debris::Vec rgb, float opacity`. Colors are normalized. The texture index is the zero-based kind. `triangulated(settings)` for flight and `remnant.triangulated()` for aftermath select either arbitrary round triangles or ordered ABC/ACD voxel sprite faces. On a plain white material use one solid UV point and the fallback RGB. The original UVs are for a dedicated projectile texture. A few snowball UVs extend slightly below zero.

## Scope and tests

The portable sphere uses conservative swept contacts, unit friction, a configurable gravity field and bounded 40 Hz steps. Its friction, low-speed cutoff, solver and material mixing approximate PhysX. The fragment solver reuses independent oriented boxes and terrain contacts without mutual collision. The Java pre-spawn code compares block shape bounds to a world position without an apparent world offset. Here terrain is resolved at the first simulation step instead. No guessed spawn shift is applied. Original mesh positions and UVs are available but a solid-color fallback samples a single texel per triangle or voxel face. Lighting, texture filtering and native draw acceptance require client verification.

Build `tests/projectiles.cpp` with C++20 and the src/include search paths. With no arguments the executable tests seed values, default policy, failed imports, spin, fast thin-wall collisions and corner clearance. Supplying the private binary adds all 10,308 triangles, 458 pieces, mode combinations, shaded and flat normals, native quad order, partial positions, zero velocity, terrain impacts, independent lifetimes and cleanup. On the supplied inputs the standalone MSVC /W4 /WX /fp:strict tests passed, including identical exports and exclusive-output protection. No game, server or native hook tests were run for this helper.

## Windows client

Run `python tools/export_projectiles.py <v190b-26.4.jar> <new-private.bin>` with your local JAR. Install the result as `mods/fABsPhysicsPro/config/projectiles.bin`. The models are excluded from both packages. Without the binary the game keeps its own rendering.

Optional `config/projectiles.json` example

```json
{"snowball":{"model":1,"impact":0,"shade":true},"egg":{"model":0,"impact":2},"enderpearl":{"model":0,"impact":1}}
```

Model 0 is voxel, 1 round and 2 classic. Impact 0 shatters, 1 bounces and 2 disappears. Defaults are voxel, bounce and flat shading. Native hits still run, including teleportation and hatching. The client tracks up to 64 projectiles, 128 recent contacts and 16 aftermath effects.

Local Bliss 3LR checks through dev.97 covered classic snowballs, shaded round and voxel pieces, bounce and disappearance. The final test matched 25 host contacts to one snowball, 23 eggs and one pearl. One chicken hatched. Pearl fragments appeared at the wall after teleportation. The earlier flight position was unreliable when a pearl disappeared. Drawing uses sampled color and strips for curved surfaces. Close-up filtering, stock impact particle overlap, remote clients, every option combination and sustained shatter performance remain open. The egg run alone recorded over 1.5 million contact operations.
