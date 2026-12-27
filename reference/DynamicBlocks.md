# 54 · Dynamic block configuration and editor hooks

## Java evidence

Compared the supplied Physics Pro v190b Fabric and Forge 26.4 archives. Twelve relevant class hashes match, covering ConfigVines, AdjustableUtil, DynamicSetting and its enum, all four setting classes, VineHelper and the three vine editor screens. ConfigClient as a whole differs between loaders. The five dynamic property keys and resetDynamicBlockSettings values match.

ConfigVines writes physics_vines_client_config.json with a customizedDynamicBlocks array. Each row uses a namespaced blockID and an integer settingID. Saving a profile replaces the list, including when empty. VineHelper.initFromConfigSettings builds reverse entries for each Can link target and preserves the explicit list separately. In the local Fabric profile 69 rows resolve to 74 entries. The five reverse targets are cave_vines_plant, twisting_vines_plant, weeping_vines_plant, kelp_plant and lantern.

| Setting ID | New editor selection | Default scale | Stiffness / damping | Explicit profile rows |
| --- | --- | --- | --- | --- |
| 0 | vine | 1 | 45 / 45 | 15 |
| 1 | oak_door | 0.85 | 1580 / 8 | 21 |
| 2 | oak_trapdoor | 0.85 | 1580 / 8 | 21 |
| 3 | oak_hanging_sign | 0.9 | 45 / 45 | 12 |

Changing the editor type creates a new instance with constructor defaults. Resetting mappings restores the complete ConfigVines list. This distinction matters for vine, whose stock row enables Side connection while a new generic row starts with it disabled. Linked Physics defaults on for all types. Vine rows have optional Can link, Fixed on bottom, No gravity and Side connection. Hinged rows have Collision enabled by default. Only the mapped fields are emitted for a typed row.

| Control | Default | Min / max / step |
| --- | --- | --- |
| Hitbox scale x, y, z | per type | 0.1 / 10 / 0.01 |
| Stiffness | per type | 0.1 / 5000 / 0.1 |
| Damping | per type | 0.1 / 100 / 0.1 |
| vineRange | 32 | 20 / 400 / 1 |
| maxLoadedDynamicBlocks | 20 | 1 / 400 / 1 |
| particleLifetimeVines | 4 | 0 / 100 / 0.1 |
| particleLifetimeVarianceVines | 3 | 0 / 30 / 0.1 |

The last four controls and vinePhysics (true) belong in physics_client_config.json. VineSettingsScreen defines the global slider bounds. The per-type limits come from Adjustable annotations. Floating values within bounds are retained without rounding to the UI step.

## Local conversion

Build tools/dynamic-blocks.cpp as a separate C++20 executable with src, include and the existing nlohmann_json 3.12.0 include directory. Use a fresh destination for each command. The Java directory contains both configuration files.

~~~text
dynamic-blocks defaults NEW_DIRECTORY
dynamic-blocks import JAVA_CONFIG_DIRECTORY NEW_DIRECTORY
dynamic-blocks verify DYNAMIC_BLOCKS_JSON
dynamic-blocks export DYNAMIC_BLOCKS_JSON ORIGINAL_JAVA_CONFIG_DIRECTORY NEW_DIRECTORY
~~~

The native file is dynamic-blocks.json with format fABsPhysicsPro/dynamic-blocks-v1, a client subset and the explicit customizedDynamicBlocks array. Imported unrelated client settings stay in the source files. Export overlays the five editor controls onto the selected original client object, replaces the mapping array, and preserves unrelated per-row fields for matching IDs and types. Conversion creates new files only. No supplied game assets or profile JSON are shipped.

## UI and runtime integration

1. Include DynamicBlockConfig.h. In physics_pro::dynamic_blocks use config::load(path) or defaults() for the initial Draft and Catalog::apply(draft) for the active lookup. Copy the draft on opening an edit session. Use newRule(type), Draft::put, erase, resetGlobals and resetMappings. Cancel discards the copy. On Apply, build a fresh catalog and validate config::document(draft) before persisting. Let the host own atomic settings replacement. Publish the new catalog at a client update boundary and rebuild affected columns. Java similarly calls VineHelper.initFromConfigSettings, save and LevelExtractor.allChanged. Catalog pointers expire on the next successful apply.
2. Resolve decoded states with Catalog::findBedrock(id, variant, hardware::State). Use variant for seagrass and legacy double plants. Preserve the primary ID of custom namespaces. Query the real registry for required properties before dispatch. A missing mapping, invalid attachment, unloaded cell or unavailable model should retain vanilla rendering. Use vines::inRange and vines::select with catalog.global() for the shared budget. Empty mappings and disabled global physics have distinct meanings.
3. For type 0 use VineBinding(rule). Feed prepared copies of each original geometry record to vines::Chain or plants::Chain with binding.rules. For mixed chains or custom partners validate Catalog::canLink and use binding.segment(cell, offset, size, model) with vines::Chain. Preserve each block's own mesh in the caller's model table. The binding factors scales above 8 into the unscaled collision input so the existing solver can handle Java's 10× maximum without changing the rendered model. Reject physically oversized geometry. Use hardware::Suspension for its default moving-support path. Custom type-0 bindings use the static support of vines::Chain.
4. For types 1–2 apply Rule::leaf() to hardware::HingedLeaf::initialize after checking the actual lower door or trapdoor properties. For type 3 use initializeSigns(solver, rule, bottomToTop). This honors edited hitboxes and link drives while preserving the special 10 / 5 hook drive. Render sign records in reverse input order with solver.pose, keeping local geometry and text pivots. Pass rule.linked and the active global lifetime settings when detaching through hardware::Solver.

## Checks and remaining scope

Standalone tests/dynamic-blocks.cpp and the conversion tool passed MSVC C++20 /O2 /fp:strict /W4 /WX. The real local Fabric 26.4 profile was read only. A temporary import and export preserved both original Java files as parsed JSON. Generated defaults equaled all 69 rows by ID and all five global values. An existing output directory was rejected without altering its file. Tests cover editable custom partners, collisions between generated and explicit keys, type constructors, separate resets, invalid fields, atomic catalog replacement, empty lists, unfamiliar fields, typed runtime adapters and solver stepping.

Safety differences include a 16 MiB input limit, nesting under 64 levels, 16,384 explicit mappings, unique valid IDs and strict value types and ranges. Java uses a map and reflection and may overwrite repeated keys or reset on a malformed file. This implementation rejects invalid drafts, retains unresolved valid IDs for portability and applies reverse entries in explicit row order. Catalog::shadowedLinks reports replaced keys. The Bedrock editor writes a draft through ModMenuBE. The client loads the mapping catalog on restart. An isolated test saved a linked pair, an X hitbox scale of 1.64, side connection and no gravity. The next launch loaded all 70 entries, range 64 and a one-object limit. An absent profile uses the original 69 mappings. An explicitly empty list stays empty.

The client checks the actual collision shape of explicitly mapped pack blocks flagged as full cubes. The packed terrain renderer can draw a custom block without passing its faces through the classic terrain hook. These models can remain stationary even when the mapping is selected. The client gives usable models priority when the active limit is full. A new pack model can use a spare slot to try to capture its faces. Once captured, it competes by distance alongside plants, doors and signs. With a one-column limit, a new bamboo rule produced a moving column and a stationary root while a closer packed model kept its ordinary rendering.
