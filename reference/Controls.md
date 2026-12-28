# Controls and debug overlay

Open **ModMenuBE → fABs’ Physics Pro → Controls**. Choose **Unbound** before moving a key to another action. Changes to shortcuts take effect when saved and the client resumes ticking. The overlay checkbox works without assigning a key. It starts off each time the mod starts.

| Action | Default | Behaviour |
| --- | --- | --- |
| Open physics settings | F7 | Opens the registered ModMenuBE settings while playing. |
| Menu physics | F6 | In the pause, start, death or disconnect menu, let the buttons move and turn. Press again to return them to the original layout. |
| Grab debris | Unbound | Hold while aiming at a loose physical block fragment. Release to drop. Changing the key releases the current grip. |
| Toggle debug overlay | Unbound | Toggles the session display once per press. |
| Toggle client physics | Unbound | Clears local effects. Press again to resume with your saved settings. Server rules and menu physics stay active. |

These controls use LeviLamina keyboard events. They do not consume keys or edit Minecraft’s settings. Choose keys that other mods and Minecraft leave free. The picker prevents duplicates within this tab and keeps existing custom Windows virtual key codes. It omits F8 from the standard list. Mouse buttons, controllers, chords and the Minecraft controls screen are outside this implementation.

The Advanced Bliss 3LR adapter can pause waves, foam and ripples in place. Rebuild older water libraries to enable this. Shaders without the pause signal can keep drawing their own water while local effects are off.

## Files

Grab stays in `block-debris.json` under `input.grabKeyCode`. The other shortcuts use optional `controls.json` in the same directory. The following values are the defaults.

```json
{
    "version": 1,
    "physicsMenuKeyCode": 118,
    "debugOverlayKeyCode": 0,
    "guiPhysicsKeyCode": 117,
    "togglePhysicsKeyCode": 0
}
```

Zero means unbound. Escape is reserved. Existing grab keys have priority over conflicting shortcuts, followed by the settings key. An invalid controls file disables its shortcuts and is left untouched. Saves preserve unrelated fields and skip files edited externally. Each file is saved independently.

## Measurement scope

The HUD shows elapsed CPU-side time in milliseconds for the client effects tick, with selected sections for weather, block debris, liquids and smoke. The total includes other work. The first tick gives an initial reading, then the panel refreshes every ten ticks using the mean of that group. Counts show live debris bodies and weather particles at the latest sample. Grab indicates an active attachment. Hiding the HUD also hides the panel. No GPU or frame-time measurements are included.

The v190b Fabric and Forge 26.4 registries and the Fabric profile use F7 for configuration, F6 for menu physics and leave grabbing and debug unassigned. The Java debug display has different stages and includes renderer-specific measurements. See [Menu physics](GuiPhysics.md) for supported screens.

## Verification

`tests/controls.cpp` checks keyboard edges, cancellation, duplicate mappings, imported codes and timing aggregation. With nlohmann JSON available, the same test covers file creation, persisted rebinds, external changes and invalid files. In a client, check F7 from gameplay, hold and release a newly bound grab key, then toggle the panel and verify HUD hiding, menu focus and world transitions.
