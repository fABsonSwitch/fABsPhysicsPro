# Client settings in ModMenuBE

Open **fABs’ Physics Pro → Config** in ModMenuBE. Changes are saved when you save or close the settings screen. Controls marked **\*** need a Minecraft restart. Other settings apply at the next simulation tick, or when play resumes if the game is paused. Changing line length restarts the line simulation and leaves the hook in place. Block defaults apply to future effects and preserve per-block overrides. **Reset this tab** restores the reset values for visible settings on that tab. Distant snow detail starts at 4 in a new profile and resets to 1, matching Java v190b. The menu is optional. Without ModMenuBE, edit the same files in the mod’s config directory while Minecraft is closed.

The number of controls depends on the installed assets and profiles. The client detects optional assets and imported settings at startup.

| Tab | Controls and files |
| --- | --- |
| General | Sprint particles in `debris.json`. Dropped items appear with a populated `item-depths.json`. Block object limits, simulation speed and break particles use `block-debris.json`. |
| Blocks | With `block-debris.json`, choose the default effect, range, lifetime, variance and scale. Individual block rules still apply. |
| Dynamic blocks | Enable the simulation and adjust scanning range, object limit, lifetime and variance in `dynamic-blocks.json`. Restart Minecraft to load changes. |
| Block mappings | Use Load by ID before editing or removing an existing block. For a new mapping, choose the type, enter a namespaced ID and check the link partner. Apply mapping keeps the edits when the menu closes. Discard changes returns to the loaded mapping and leaves applied edits intact. Restore all mappings replaces custom entries with the 69 original mappings. |
| Mobs | Enable local death effects and triangle shading in `mobs.json`. When present, `mob-rules.json` controls the default mode, lifetime, variance, limit and joint settings. Otherwise the menu uses the mode and joint settings in `mobs.json`, including the old breakable fallback. |
| Ocean | Waves, spray, buoyancy, targeting, tessellation and rain impacts use `config.json`, `water-effects.json`, `buoyancy.json`, `targeting.json`, `ocean-detail.json` and `surface.json`. Wave rendering depends on a compatible Arke pack. |
| Liquids | The CPU solver uses `liquids.json`. Existing version 1 files stay at version 1. |
| Cloth | Banners, leads and fishing lines use `cloth.json`. Wearable options appear with `physics_cloth_config.json` and a `cloth` directory. Matching models and assignments are required. |
| Projectiles | With `projectiles.bin`, choose the model, impact and shading for snowballs, eggs and ender pearls. The first edit creates `projectiles.json` if needed. |
| Snow | Tracks, experimental terrain and appearance use `snow.json`, `snow-render.json` and `snow-shapes.json`. Enable terrain rendering to see the simulated surface. |
| Weather | Wind, density, opacity and weather replacement use `weather.json`, `surface.json` and `weather-overlay.json`. |
| Smoke | Choose Off, Pixelated or Volumetric (CPU). Set range, density, particle limit, Nether visibility and emission from campfires, Blazes and other smoke events. |
| Pixelated | Adjust fire smoke, lifetime, open air timing and separate RGB colors for light and dense smoke. |
| Volumetric | Adjust quality, size, fire emission chance, color, lifetime and open air timing. Self-shadowing and puffiness control how much light passes through the simulated smoke. |
| Fire | [Flames, sparks and embers](Fire.md) use `fire.json`. The effects pack supplies the atlas. Restart after changing these controls. |
| Sounds | Volume and pack options use `wind-audio.json`, `water-effects.json`, `liquids.json` and optionally `block-debris.json`. The local wind and splash sounds require their audio packs. |

## Smoke settings

All three smoke tabs share `smoke.json` and require a restart. Enable the effects pack to see custom smoke. Off disables the extra smoke and leaves Minecraft particles alone. Volumetric mode uses a CPU approximation. Pixelated is the default.

Opening the menu leaves a missing file alone. The first change saves only edited keys. The client supplies defaults for the rest, including a particle limit of 6,000. Pixelated mode can simulate up to 4,096 particles and volumetric mode up to 6,000. Higher saved limits remain intact. Each tab resets independently, so resetting Smoke leaves both modes’ color and lifetime settings alone.

## Scope and checks

The settings groups follow the supplied Fabric and Forge v190b 26.4 screens. Bedrock uses its own defaults and bounds. Some sliders use a smaller practical range than the file reader allows. A custom value outside that range stays in the file and its control is hidden. Key bindings, world collapse permissions, asset imports and individual rule tables remain outside this client menu.

Only files with changed values are written. The menu checks the original file again before replacing it. If the file changed externally or a write fails, check the LeviLamina log and reopen Minecraft. A saved file retains unknown JSON fields but may change indentation and member order and lose comments.

[Portable tests](../tests/physics-menu.cpp) check identifiers, categories, bounds and choice mappings. Include nlohmann/json to also exercise persistence, imported mob rule priority, old settings, nested block and projectile values, unknown fields and concurrent edits in a temporary directory. The binding check covers 50 live settings. Advanced profiles marked `FPP-tune1` also expose eight restart controls for wave height, speed, horizontal scale, clear weather, rain, thunder, foam amount and opacity. The ocean simulation and compatible shader both read the saved settings on startup. Other shader profiles keep their exported values.

In a local 26.60.14 client with ModMenuBE 0.3.0, 83 controls appeared across ten tabs. A line length of 5.5 and smooth banner shading persisted through a restart. Resetting Cloth during a cast applied the default length of 12 and disabled smooth shading. The snow track distance changed from 48 to 95 and back without a world reload. All 19 backed-up files matched their initial JSON values afterward. Other controls still need individual gameplay checks.

With the installed test profiles, dev.122 registered 88 settings across 12 tabs including the separate block mapping editor. The schema then covered 97 possible settings. Liquid amount supports 1–256, particle radius 0.020–0.250 blocks in steps of 0.005 and shrink time 0–10 seconds in steps of 0.1.

The menu defines 146 settings across 16 categories, plus separate editors. Automated tests cover JSON encoding, reloading and reset values for every setting. The standard test profile exposed 140 controls. Imported mob rules replaced three of those and added six, bringing that profile to 143. These checks cover storage and validation. Visual and gameplay effects need separate testing.
