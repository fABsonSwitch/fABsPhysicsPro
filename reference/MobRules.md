# ID 37 · Per-mob rules

[MobRules.h](../src/MobRules.h) · [Portable tests](../tests/mob-rules.cpp) · [Death policy](RagdollPolicy.md) · [Model roles](RagdollRoles.md)

The supplied v190b Fabric and Forge 26.4 JARs have identical class bytes for `ConfigMobs`, `MobSetting`, `MobSettingsScreen`, `AdjustableUtil`, `RagdollMapper` and `VanillaRagdollHook`. The relevant `PhysicsWorld.updatePhysicsObjects` instructions also match. Inspected both as data without launching the mod.

## Configuration

`ConfigMobs.getMobSetting` resolves the registered entity type to its complete namespaced identifier. Unknown keys inherit from a shared parent. Duplicate identifiers in the Java array replace earlier entries. Resetting overrides returns every key to the parent. The global runtime mob toggle disables all types, even explicit overrides. A main type of Off still allows explicit enabled overrides while that toggle is on.

| Ordinal | Effective type |
| --- | --- |
| 0 | Articulated |
| 1 | Blocky |
| 2 | Fractured |
| 3 | Fractured Blood |
| 4 | Off |
| 5 | Inherit the main type |
| 6 | Breakable |
| 7 | Breakable Blood |

The fields inherit independently. Lifetime 100 and variance 30 are inheritance sentinels only on per-mob entries. A null or missing animation lookup inherits the main animation. Java serializes a null animation as −1 and looks up signed 64-bit animation identifiers. An unresolved main animation falls back to the default linear shrink over 0.5 seconds. Settings for joint force, blood count and the active limit are global. The menu uses lifetime 0–100, variance 0–30, force 0–4, blood 0–5 and limit 1–256. Defaults are 4, 3, 1, 1 and 16 respectively.

`rules::fromJava(client, mobs, animations)` accepts already parsed nlohmann JSON objects from `physics_client_config.json`, `physics_mobs_client_config.json` and `physics_animations_client_config.json`. The template has no file I/O. Bound file sizes and nesting in the caller. The importer rejects malformed data as a unit, including recursive main rules, and bounds each collection at 4,096 entries. This stricter import policy avoids installing a partial set. The book retains curve, type and duration. Animation particle-spawn lists, sounds and other effects remain separate.

## Client handoff

```cpp
namespace rules = physics_pro::ragdoll::rules;
rules::Book book;
book.main.type = 0;
book.set("minecraft:cow", {3, 4., 3., -1});
book.set("minecraft:creeper", {4});
book.enabled = runtimeMobToggle;
auto choice = book.lookup(actorType);
if (!choice.enabled()) return false;
```

Use a fully namespaced type ID. After filtering equipment, use `choice.family` with the role mapper when articulated. For a known custom model, declare a verified family with `book.setFamily(id, family)` or provide explicit connections to the mesh bridge. The Java mapper invokes custom hooks before the vanilla mapper. A missing rig falls back to independent cuboids in `PhysicsMod.blockifyEntity`. For complete valid geometry call `choice.effectiveType(mapped)` to select that fallback. Preserve native death rendering for an invalid capture. Do not infer a rig from part count.

Use `choice.settings` for the rig or fragments. `choice.type` identifies the actual mode. The older settings enum only represents the three articulated modes. Sample `choice.duration(unitFloat)` once per rig, and use `choice.appearance(remaining)` for curve-aware scaling and opacity. Loose bodies independently sample their own timers with `choice.animation.speed`. Existing fragment drawing accepts a linear animation. Applying a non-linear per-fragment curve still needs a renderer connection.

## Equipment and limits

`RagdollMapper.filterCuboidsFromEntities` calls registered filters followed by the vanilla filter. Its final pass removes HumanoidArmor, CustomHead, Wings, ItemInHand, Arrow, Deadmau5Ears, Cape, SpinAttackEffect, ParrotOnShoulder and BeeStinger layers. The Nautilus branch also removes SimpleEquipment. `rules::keep` implements that classification. A player skin hat, sleeve or jacket is separate from worn armor. Use actual feature provenance when available. The Bedrock capture does not yet establish a Java feature class for every controller.

Java also trims special models by their own traversal order. It keeps at most eight iron golem cuboids, eleven spider cuboids, nine for adult striders and withers, six for non-baby sheep and 65 for dragons. Phantom trimming uses the base model count. Several other models, including skeletons and drowned, trim to base count outside articulated modes. Applying those raw indices to differently ordered Bedrock controllers would discard unrelated parts. The portable mapper instead validates named roles. Special masks, custom Java hooks and model-specific extra layers remain runtime work.

The Java active limit starts despawning older entries after admitting new ones. Retire expired rigs first and pass an oldest-first range to the helper. Exclude loose fragments, separate particles and special Java DynamicRagdoll objects with a null timer.

```cpp
rules::fadeExcess(active, book.limit, [](auto& body) {
    return rules::Resident{body->fragmentsModel ? nullptr : &body->time, body->animation};
});
```

The first pass counts non-kinematic ordinary rigs with more than the animation duration remaining. The second walks the list head-first, shortening each selected timer to the duration at most. An already fading head entry consumes an iteration, matching the Java loop. The return value counts timers actually shortened. Keep a separate hard resource budget for transient overlap.

## Checks

Standalone MSVC C++20 /O2 /W4 /WX /fp:strict tests passed without a JSON dependency and with nlohmann 3.12.0. Passing the supplied Fabric profile's `config/physicsmod` directory as the optional test argument parsed its three existing files read-only, with main type 0 and limit 16. Tests covered all ordinals, disabled precedence, sentinel fields, animation fallback, custom families, duplicate IDs, malformed input, equipment filtering and the two-pass limit. Dev.84 accepted 20 captures with zero draw failures in the dedicated check. An explicitly mapped custom humanoid used the four-second breakable rule, a cow used two-second blocky physics and 18 husks inherited articulated physics with a five-second override. Two timers shortened at the default limit. Dev.83 left a disabled creeper on stock rendering. An armoured husk in dev.81 lost its equipment with the original render layer. Other equipment layers have not all been verified. The original and replacement can briefly overlap at the start of a death.

## Using a local rule set

With the game closed, enable `ragdolls` in `mobs.json`. Run `python tools/export_mob_rules.py <config/physicsmod> <config/mob-rules.json>` with the Java settings directory and a new file in the mod's configuration directory. Only mob, joint and animation settings are exported. If present, this file takes precedence over the simple mode, force and intensity fields. Move it aside to return to the simple settings.

Map an add-on identifier under `families`, for example `{"example:sentinel": "humanoid"}`. Valid layouts are `humanoid`, `player`, `quadruped`, `creeper` and `spider`. Matching bone roles are required. An unregistered model with complete cubes can use loose pieces. A failed rig bind leaves the original death visible.
