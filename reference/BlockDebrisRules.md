# ID 26 · Block-specific rules and Java configuration

[BlockDebrisRules.h](../src/BlockDebrisRules.h) resolves independent per-block overrides. [BlockDebrisConfig.h](../src/BlockDebrisConfig.h) reads a standalone native `config/block-debris.json`. The local converter [block-debris-config.cpp](../tools/block-debris-config.cpp) uses C++20, the project's nlohmann/json headers and the src include directory. It has no Bedrock or Java runtime dependency. Commands take a directory containing the three Java files, usually the profile's `config/physicsmod` folder. Each write requires a fresh directory.

```
block-debris-config defaults NEW_NATIVE_DIRECTORY
block-debris-config import JAVA_CONFIG_DIRECTORY NEW_NATIVE_DIRECTORY
block-debris-config verify PATH_TO_BLOCK_DEBRIS_JSON
block-debris-config export PATH_TO_BLOCK_DEBRIS_JSON ORIGINAL_JAVA_CONFIG_DIRECTORY NEW_JAVA_DIRECTORY
```

Defaults provide an empty override table, the parent fractured rule and three basic animations. Import reads the Java block, animation and selected client settings. Export replaces the block and animation documents from the native configuration and merges the selected client keys into the original client file, preserving unrelated fields. Use an imported configuration to retain all original animations and override entries. Formatting and object member order may change. No source files, shader packs, media or game installations are included. The optional native `aliases` dictionary maps exact namespaced Bedrock names to exact namespaced Java IDs. It is omitted on Java export. A missing namespace on a runtime lookup implies minecraft.

```cpp
auto rules = physics_pro::debris::config::load(configPath);
rules.apply(client.world.config);
auto stats = client.tick(player, rules, onWaterEntry);
auto effect = rules.visual(body.name, body.life);
```

Parse into a fresh object and swap only after successful validation. The adapter's enable switch stays under caller control. Runtime generation already consumes mode, lifetime, variance and scale through the configure callback. The renderer and solver need explicit integration of per-body animation speed, scale and alpha. Use `rules.animation(name).speed` as the lifetime minimum at spawn and `rules.visual(name, remainingSeconds)` in place of the default linear shrink. Preserve scale overshoot for elastic and bounce curves. Particle-spawn lists are retained for export only. Neither this library nor its tests activate vanilla effect suppression.

## Reference findings

The v190b Fabric and Forge classes match for ConfigBlocks, ConfigAnimations, BlockSetting, AdjustableUtil, CurveType, AnimationType, Bezier, EaseInBounce, EaseOutElastic, PhysicsRenderable and MainRenderer. ConfigBlocks maps identifiers using the last matching entry. Missing entries inherit. BlockSetting uses independent sentinels for type (4), lifetime (100 s), variance (30 s), scale (8) and animation (unresolved ID, normally −1). The parent unresolved animation falls back to the built-in linear half-second shrink. Modes 0 through 5 are fractured, whole, particles, off, inherit and crumbled. Visible shape, tint and texture come from the block model. The Java rules contain no per-block fields for these or for distance. The client range is global. The native parser validates the Java UI ranges, rejects malformed input atomically and rejects a recursive parent rule.

The ordinary despawn curve takes remaining time divided by speed. The three cubic control pairs are (0.9, 1), (0.06, 0.1) and (0, 2). The linear, elastic and piecewise bounce paths are separate. Vanish uses unit size and fades alpha. Shrink and vanish uses both, capping alpha at one. Burning bodies have separate animation logic and are outside this module.

[block-debris-rules.cpp](../tests/block-debris-rules.cpp) passed MSVC /std:c++20 /O2 /W4 /WX /fp:strict. The optional two arguments are the source Java configuration directory and a new temporary output directory. The supplied Fabric 26.4 profile yielded 1,311 inherited entries and seven animations. The three parsed JSON files matched their original values after import and export. Tests also cover duplicate identifiers, aliases, malformed data, all six curves, rule resolution, actual solver spawn settings and existing-output rejection. These are offline checks.
