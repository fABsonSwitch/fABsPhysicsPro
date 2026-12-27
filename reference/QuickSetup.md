# Quick setup in ModMenuBE

The supplied Fabric and Forge 26.4 v190b archives agree on the normalized `javap -p -c` trace of `net.diebuddies.physics.settings.QuickSetupScreen`. The reference methods are `createCategories`, its 28 action lambdas, the `apply*` helpers, `saveSetupState`, `onClose`, `skipAndExit` and `finishSetup`.

## Supported presets

All cards begin at **Keep current**. The low, medium and high labels are Java hints. They are not Bedrock performance measurements.

| Card | Effects of confirmation |
| --- | --- |
| Mob deaths | Off, blocky, ragdoll or fractured. Sets the native master switch and the active default. Imported settings also use 4 seconds lifetime and 3 seconds variance. Individual rules remain. |
| Default block debris | Off, blocky, particles, crumbled or fractured. Restores 4 seconds lifetime, 3 seconds variance and scale 1 on the default rule. Crumbled uses persisted ordinal 5. |
| Weather and wind | Toggles both precipitation physics and wind. |
| Ocean | Off, waves or subdivided waves. Uses the current active shader. No Iris reload, shader switch or automatic change to ocean detail. |
| Snow terrain | Off, cubic or rounded. The two positive choices explicitly enable the experimental Bedrock renderer. Cubic uses shape 1 without smooth shading. Rounded and off use shape 0 with smooth shading. |
| Dynamic blocks | Changes only the global vine physics toggle. |
| Fire and smoke | Off disables flame switches and smoke. Fire enables both block and actor flames with smoke mode OFF. Pixelated and volumetric enable both flames with their respective smoke mode. Only pixelated disables extra fire smoke. The separate Java pixelated flame style has no native switch. |
| Liquid streams | Toggles local liquid simulation without changing budgets. |

The **Cape cloth** card changes cape physics and wearable cloth together after a restart. Banners, leashes and fishing lines keep their own settings. Server block collapse stays under the world owner's control. Cards require every affected control to be available, validated and in range.

## Session and save behavior

Java offers a title-screen wizard with image previews. It can show the four normal and six Pro categories separately. Clicked choices are applied as the wizard progresses, and skipping preserves previous changes. ModMenuBE v1 exposes tab controls with help text. Quick setup appears first until the next registration after completion and remains available at the end for manual reruns. It does not open the menu automatically.

Selections are staged until **Confirm**. **Clear choices** discards this draft. **Skip setup** followed by **Confirm** discards unconfirmed choices and records completion. Previously confirmed edits and edits in other tabs remain. No feature is enabled just by opening or closing setup. Restart to pick up all non-live settings.

Java v190b draws preset textures and allows manually reopening Quick setup from the settings screen. The ModMenuBE v1 table has no image control. On hosts with string controls, **Preview** and **Before and after** compare the entire draft against the current menu values. **Next change** cycles through changed settings, including the lifetime and scale changes bundled with some presets. A star marks changes that need a restart. These text fields ignore edits. Other tabs can change the starting values while a draft is open.

**Reset setup progress** followed by **Confirm** and a successful menu save clears both local completion flags. This native convenience puts Quick setup first next launch. It discards only the unconfirmed draft. To restore physics defaults, use **Reset this tab** on the relevant settings tab. A later confirmation supersedes an earlier pending progress change.

Confirmation validates the whole selection and checks targeted source files against the menu snapshots before queueing changes. The standard store saves edited files independently, so a later disk error can leave a partial save. Completion waits for every dirty field and mapping to save successfully. The local `quick-setup.json` v1 marker keeps both `quickSetupNormalComplete` and `quickSetupProCompleteV2`. First creation never replaces a competing file. An unknown or malformed marker disables this tab and leaves ordinary settings available. There is no modification to Java profiles or shader assets.

## Checks

`tests/quick-setup.cpp` exercises preset ranges, defaults, ordinal gaps, field visibility and rejected multi-card changes. With nlohmann/json available it also exercises a fake C menu and isolated settings files, skip, rerun, simultaneous edits, unsuccessful saves, invalid markers, imported flags and a two-file fire and smoke update. `tests/quick-setup-review.cpp` checks read-only previews, step-through, reset, partial flags, conflicting file edits and save ordering. Actual menu layout, refresh after a button press, save callback timing and gameplay still require a client check.
