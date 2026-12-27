# Custom wearable rules, ID 45

The supplied v190b Fabric and Forge 26.4 archives have matching bytes for ConfigCloth, ClothRules, ClothConstants and MixinPlayerRenderer. The supplied Fabric profile contains an empty active customization map and 75 cached wearable sets. No presets are assigned by these helpers.

## Portable use

* Include `ClothAssignments.h` with the project's nlohmann/json dependency. `physics_pro::cloth::assignments::Book::read` accepts Java's `physics_cloth_config.json` shape. `json()` returns the same structure, with version, entityCustomizations, part names and arrays of strings. Duplicate entries are coalesced. Unresolved names survive round trips.
* Build a `Catalog` keyed by the case-sensitive DAE filename stem. `Rules::read` accepts the original .rules fields. Missing rules default to category Unknown, dynamic true and unrestricted parts. `Book::add` accepts an allowed part. `setCategory` replaces that category and removes symmetric conflicts, including the special all category. An empty name clears that category. Supply a part explicitly for an unrestricted rule. The fallback for multi-part rules uses declared order where Java's Set iterator order can vary.
* `resolve` tries the actor's string UUID first. Then local players use physicsmod:yourself only. Remote players try physicsmod:player: followed by the exact name, then minecraft:player. Other actors use their namespaced type. Selection replaces the entire part map. Preserve explicit empty maps. The client checks the player's Bedrock UUID. When migrating an assignment made for a Java UUID, change its key to the corresponding Bedrock UUID or use one of the player keys above. The client does not link accounts. Only the player renderer and settings helpers were found referencing getCustomizationParts, so visible nonplayer customization remains unverified.
* Call `plan(actor,catalog,visibility,camera,position,equipped)` with equipped slot names such as head, chest, legs or feet, filtered to correctly slotted equippables. With forceArmor disabled, matching hideArmor entries hide the equipped piece. With it enabled, matching equipment hides the cloth. An equipped elytra excludes ordinary body cloth. Elytra-category pieces can replace actual worn elytra in their own path. Back overrides the vanilla cape. A selected layer's ignoreParts excludes collision boxes, while hideParts is a separate model visibility mask. Check for a resolved part and usable texture before hiding any stock geometry. The plan is metadata only.

## Private model conversion

To stage a whole local library, point the batch exporter at a flat folder of DAE models and their companion files. The destination must be new. Omit the final option to leave assignments out.

```sh
python -B tools/export_cloth_library.py <source> <destination> --config <physics_cloth_config.json>
```

The exporter keeps original piece names inside the JSON and gives each model and texture a matching, path-safe file stem. Check the reported list of unresolved assignments. The output contains a mod config folder and a resource pack texture folder. Merge those into the test mod configuration and a resource pack you control. It does not create a pack manifest or install anything. Keep exported files out of source control and public archives.

Run `python -B tools/export_cloth_piece.py <local-wearable.dae> <new-private.json>`. The converter accepts one primary mesh, an optional Player overlay and adjacent rules. The result contains model geometry. Keep it private and outside repositories and packages. No network, resource installation, image export or profile writes occur.

Use `Wearable::read` on the converted JSON. Feed its cloth pattern into the ID 44 solver or rigid draw helper according to dynamic and distance. The optional Player overlay is rigid. Java flips the accompanying PNG vertically for custom cloth. If using an unflipped local texture, invert V at submission. A specialTexture of minecraft:playerskin selects the player's body texture. Other special identifiers require an explicit native resource mapping. Retain companion textures locally. The exporter preserves explicit lines, per-corner UVs and vertex color controls. It skips unsupported polygon faces like the Java Verlet path. It does not implement Java's remote library client, custom asset distribution, a selector UI or special non-cloth rendering of arbitrary polygons.

## Checks

`tests/cloth-assignments.cpp` covers UUID/name/type precedence, empty self fallback, invalid data, restrictions, conflict direction, all, armour, elytra and visibility. It also accepts private piece JSON paths as optional arguments. MSVC /O2 /W4 /WX /fp:strict passed. All 75 cached DAEs converted in a temporary directory, parsed, initialized and completed one physics tick. Two had additional player overlays. No cache files were retained by the tests. Native rendering, identity mapping and visibility have no live evidence from these checks.

## Local installation on Windows

1. Convert a wearable with the exporter above. Save its JSON at `mods/fABsPhysicsPro/config/cloth/stripes.json`. Use a lowercase filename stem with letters, digits, underscores or hyphens.
2. Put the corresponding unmodified PNG in an active resource pack at `textures/fpp/cloth/stripes.png`. Use matching filename stems. Keep private library assets local.
3. Save the assignment in `mods/fABsPhysicsPro/config/physics_cloth_config.json`. The name inside the JSON is the original DAE name. Restart the client after changes.

```json
{"version":"1","entityCustomizations":{"physicsmod:yourself":{"body":["Stripes Cape"]}}}
```

The client applies up to 16 visible pieces at a time. The active radius defaults to 48 blocks. Outside it, pieces follow the body rigidly up to 128 blocks. A local camera in first person suppresses the layer. The client uses six animated bones with standard player collision boxes and a standing or crouched torso fallback. Cape physics in the Cloth menu enables all wearable simulation, including a built-in 10 by 16 quad grid for skins with a loaded cape texture. Existing version 1 settings inherit the default without rewriting the file. Restart after changing the switch. A Back assignment takes priority and elytra suppresses the torso layer. The minecraft:playerskin rule resolves the active player model's default colour texture with the original mesh V coordinate. The local striped test mesh drew in third person in dev.140. Verify individual remote skins and skin changes separately. An Elytra-category assignment on body replaces equipped elytra when Prioritize armor is off. Without equipped elytra the Back assignment takes precedence. Other special textures and nonplayer models remain unsupported.

A piece can request hideArmor slots (head, chest, legs, feet) and hideParts bone names. Masks apply only to that player's recently submitted pieces. They do not change equipped items. The renderer restores masked bone transforms after the actor pass. Set forceArmor to true to keep equipped armour and skip conflicting pieces.

With the dev.145 client, a test outfit alternated between a Back cape and Dragon Wings in the same world. Mesh positions follow the interpolated feet origin during a fast fall. The attachment stayed on the player but the wing membranes stretched. Gliding, remote players and replacement of a skin cape still need visual checks.

In dev.143 a local Back assignment drew a continuous test cape, hid a diamond chestplate as requested, yielded to elytra and returned on removal. The test recorded 3,252 draws, no failed submissions and 31 missing-resource events. This test used a separate diagnostic texture. Replacement of an actual equipped skin cape, remote identities and individual part visibility still need visual checks.

In dev.99 on the local Windows client, the assigned striped cape appeared in third person with Bliss 3LR, disappeared with elytra and returned with a diamond chestplate. Its source mesh contains ten disconnected strips. A turn separated them visibly. The client reported six posed parts, 1,832 simulation steps and 2,962 successful draws. This run did not validate terrain contact, swimming, remote players, all outfits or stock skin cape replacement.
