# ID 38 · Local Java item-depth table

[Exporter](../tools/export_item_depths.py) · [Tests](../tests/test_item_depths.py) · [Pose integration](DroppedItem.md)

Use the local Minecraft **26.4 game JAR**. The Physics Pro mod JAR contains the rendering rule, while the game JAR supplies the item models and textures. The Python 3 exporter uses only the standard library and reads archive members in memory. It creates a new UTF-8 JSON file exclusively. Existing files are left intact.

```powershell
$game = "$HOME/AppData/Roaming/ModrinthApp/meta/versions/26.4-0.20.1/26.4-0.20.1.jar"
python tools/export_item_depths.py "$game" item-depths.json
```

The output has exactly two fields. `format` is `fABsPhysicsPro/item-depths-v1`. `depths` maps namespaced Java item-model IDs to Z extents in blocks. No texture data, model geometry or code is included. Keep the generated table local.

## Measurement

The v190b `MixinItemEntityRenderer.extractRenderState` predicate is **depth > 0.0625**. In Java 26.4, `ItemClusterRenderState.extractItemGroupRenderState` requests GROUND. `CuboidItemModelWrapper.computeExtents` collects actual baked face vertices. `ItemStackRenderState.visitExtents` applies each layer's display and local transforms before taking the union. This differs from testing the item ID, collision box or unscaled item mesh.

- The exporter resolves parent models, inherited display settings and texture references. Axis-aligned cuboids contribute only the corners of present faces. The supported display transform centers coordinates, applies the GROUND scale and adds the translation, including the game's clamping.
- `ItemModelGenerator` uses 7.51 and 8.49 for the front/back planes in model pixels. Its extruded sides reach 7.5 − 0.001 × layer and 8.5 + 0.001 × layer. The tool examines alpha in static PNGs to determine whether sides exist. Generated models can use five consecutive layers. The ordinary GROUND scale of 0.5 halves the raw one-pixel thickness.
- The ground display-context branch is selected directly. Dropped items lack a living owner, so using-item and fishing-cast conditions are false and use-cycle reads zero. Other conditional branches are accepted only when all available alternatives and a fallback resolve to identical bounds. Supported composites combine their layer extents.

## Local verification

The supplied 26.4-0.20.1 archive yielded 1,562 of 1,686 definitions in a 64,228-byte file. Of these, 793 are thick and 769 are thin, including 24 exactly at the threshold.

| Java item examples | Z extent |
| --- | ---: |
| diamond, iron_ingot, stick, bow, trident, spyglass | 0.03125 |
| potion | 0.03131251037120819 |
| acacia_button, end_rod | 0.0625 |
| stone, oak_planks, oak_slab, crafting_table | 0.25 |

```powershell
$env:FPP_GAME_26_4 = $game
python -B tests/test_item_depths.py -v
```

All four tests passed, including the optional game JAR comparison. The synthetic cases also exercise exclusive creation, sprite transparency, stacked layers, transformed bounds, conditional ambiguity, parent cycles and malformed references.

## Limits

The 124 omitted definitions include special renderers, tilted or independently transformed geometry, unsupported texture metadata, missing models and unresolved item-state alternatives. Examples are shield, chest, beds, diamond_helmet and air. The script targets vanilla definitions in the Minecraft namespace. Dynamic item-model components, resource packs and Bedrock geometry can differ. Match known identifiers explicitly and keep ordinary rendering if the mapping is unknown. An absent entry does not imply a flat model. This export does not verify Bedrock graphics or install any resources.
