# ID 38 · Dropped-item pose

[Portable transform and tracker](../src/DroppedItem.h) · [Tests](../tests/dropped-item.cpp)

## Java 26.4 v190b

The Fabric and Forge archives have byte-identical `MixinItemEntityRenderer`, `MixinItemEntityRenderState`, `ItemEntityRenderStatePhysics` and `GeneralSettingsScreen` classes. The supplied Fabric profile and both loader defaults enable `itemPhysics` with `itemRotationSpeed` 1. The slider range is 0–2 with step 0.01. Checked matching Java 26.4 game classes for stack-copy and extraction behavior.

- At the return of `ItemEntityRenderer.extractRenderState`, the mod checks the toggle and nonempty model. It tests the rendered GROUND model bounding box's Z extent strictly greater than 1/16 block. This classification controls both ground behavior and copy placement.
- In air the mixin updates the entity's float `flyDist` once per extraction. It computes `step = partialTick / 20.f * 1000.f * .1f`, then `spin = float(double(spin) + double(step) * (.005 * double(rotationSpeed)))`. In water the entire multiplier becomes 0.002 even with a zero speed setting. The accumulated value is not wrapped. Extraction frequency affects motion because the input is the partial tick. Vanilla item movement emits NONE and skips the ordinary movement-emission increment to this field.
- On land, thin items, tridents and spyglasses reset spin to zero. Other thick models retain their landing angle. Trident and spyglass exceptions do not change the copy layout.
- At the head of `submit`, the item rotates around +Y by the entity's stable bob offset, then +X by π/2 plus spin. The standard time-based vertical bob and continuous vanilla yaw are omitted. Local translations are applied after these rotations. A thick model draws once at (0, −0.145, 0). Thin copies begin at local Z = −0.05 × (copies − 1) and advance by float 0.05 in draw order. The matching `ItemClusterRenderState.getRenderedAmount` maps counts 1, 2–16, 17–32, 33–48 and 49+ to 1, 2, 3, 4 and 5 copies.
- The mod preserves the base entity submit. Dropped stacks retain vanilla motion, pickup, merging and despawn. Projectile particle lifetime settings do not govern these actors.

## Bedrock client

[Native renderer](../src/client/DroppedItemRender.cpp) · [Local depth export](ItemDepths.md)

The 26.60.14 client reads `mods/fABsPhysicsPro/config/item-depths.json` on startup. Missing files and unmapped IDs keep stock rendering. Optional fields are `itemPhysics` (default true) and `itemRotationSpeed` (default 1, range 0–2). The item group hook preserves the original mesh, texture and lighting. Each copy uses a scoped transform. The client corrects for the distance between actor position and feet, then adds half a flat item's thickness or the block ground offset. UI, maps, framed items and pretransformed groups bypass the pose change.

The tracker keys extraction by runtime ID, age and partial tick so a second pass at the same time does not accelerate the item. It holds up to 512 entries, clears on level or dimension switch and checks for removed actors every 256 eligible groups. Unknown, empty and over-capacity entries retain normal rendering.

In dev.88, a stone platform with adapted Bliss 3LR showed one flat diamond, four layers for 34 iron ingots and distinct landing angles on dirt and stone. An emerald was visible in the water cell. Diamond and emerald pickups appeared in the hotbar and the inventory still rendered. The session recorded 50,816 poses including 1,660 airborne and 1,216 water samples, 100,115 copies and 45 stale entries removed. The rotation rate was checked numerically. The underwater view did not resolve the exact rate. Framed items, modified snow surfaces and all item identifier mappings still need separate checks.

## Checks

Standalone MSVC C++20 /O2 /W4 /WX /fp:strict passed. Tests check raw float words across mixed air/water partial ticks, the depth cutoff, both landing exceptions, copy thresholds, translation accumulation, rotation order, multiple passes, offscreen reappearance, ID reuse and bounded cleanup. These are portable checks only.
