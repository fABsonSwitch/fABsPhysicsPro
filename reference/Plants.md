# 50–51 · Tall plants and aquatic plants

The Fabric and Forge v190b 26.4 archives have matching SHA-256 class hashes for ConfigVines, VineSetting, DynamicSetting, VineHelper, VineRagdoll, IRigidBody, BasicRigidBody and MixinClientChunkManager. ConfigVines.loadDefaultConfigSettings and the local Fabric 26.4 physics_vines_client_config.json agree on these defaults.

| Java blocks | Stiffness | Damping | Gravity when attached and dry |
| --- | ---: | ---: | --- |
| tall_grass, large_fern, sunflower, lilac, rose_bush, peony | 110 | 48 | off |
| sugar_cane | 2300 | 90 | off |
| tall_seagrass | 110 | 48 | on |
| kelp with kelp_plant as partner | 45 | 45 | on |

All use bottom-fixed linked physics, unit hitbox scales and no side connection. VineSetting.createRagdoll accepts even a single cell. It searches upward, anchors the lowest mesh and disables its contact mask. Short grass, small ferns, short seagrass and other flowers have no such defaults. There is no independent foliage animation clock or model exporter to import.

## Integration

- Use `plants::classify(id, variant)` and `plants::Block{cell, kind, offset, size, model}`. Bedrock vanilla blocks.json uses reeds for sugar cane and one kelp ID. The vanilla_1.21.0 overlay has the six distinct land plant IDs. Bedrock seagrass requires the 26.60.14 SeagrassType enum value, 1 DoubleTop or 2 DoubleBot. Skip 0 Default and unknowns. The optional legacy double_plant mapping uses DoublePlantType. Supply decoded state values, never raw block data. VanillaStates::SeagrassType and DEPRECATED_DoublePlantType are marked MCNAPI. Check for the matching state descriptor on the block type and use Block::getState<T> or inspect its serialized states. UpperBlockBit is MCAPI. Preserve exact half, kelp tip, foliage tint, flower geometry and cutout material in the model key.
- Group contiguous columns of the same normalized species bottom to top. Use `plants::Chain::initialize`, `advance(seconds, scene)`, `block(i)` (optional value), `worldPoint(i, local, partial)` and `pose(i, partial)` as in [Vines](Vines.md). Pass all dynamic types through the same range and nearest-object selection budget. The wrapper checks species before forwarding geometry and an explicit rule to the existing solver. Plant index zero is the bottom. Use `extend` for growth at the top, `refresh` for changes such as kelp tip to stalk, and `detach` to release the changed block and everything above it. Use compatible loaded cells only.
- Supply sheltered wind, terrain shapes and moving actor bounds each step. For scene.fluid(position), return `plants::fluid(position, FluidCell{ownHeight, sameFluidAbove, flow, bubble, wave})`. Read the fluid at the body's current center, including secondary water. BasicRigidBody.updatePhysics raises the local height to one for matching fluid above and requires fractional Y strictly below that height. Ordinary downward flow clamps to zero. Bubble columns replace vertical flow with −2 for drag or +8 for lift. An ocean sample takes priority, with nonnegative relative wave Y counting as wet. The shared solver applies wet damping 2.355, buoyancy and 4.6 times flow, plus wave corrections. Dry aquatic segments regain ordinary gravity. An omitted fluid provider means dry air.

## Verification and limits

MSVC C++20 /W4 /WX /fp:strict /O2 passed tests/plants.cpp for the nine families, aliases, unsupported variants, dry wind, wet currents, wave precedence, bubble columns, moving contacts, pivots, growth, cuts and buoyancy. The shared portable solver approximates PhysX. Custom Java config loading, native state reads, meshes, shader wind interaction, waterlogged sampling and gameplay remain unverified. Preserve vanilla rendering until a complete sampled replacement exists.
