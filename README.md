# fABs’ Physics Pro

A physics mod for Minecraft Bedrock on Windows. Break a block into tumbling fragments, leave tracks in snow and watch mobs fall on impact. The dedicated server supports opt-in block collapse and exposes boat registration, wave sampling and wind data to other mods.

**Stable release v1.0.0** · LeviLamina 26.60.14 · Windows x64

[Client ZIP](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/fABsPhysicsPro-1.0.0-client-windows-x64.zip) · [Dedicated server ZIP](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/fABsPhysicsPro-1.0.0-server-windows-x64.zip) · [Release notes and checksums](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/tag/v1.0.0)

**Latest pre-release v1.0.1-beta.3** · Updated water, plant physics, capes and replay support

[Client ZIP](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/fABsPhysicsPro-1.0.1-beta.3-client-windows-x64.zip) · [Dedicated server ZIP](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/fABsPhysicsPro-1.0.1-beta.3-server-windows-x64.zip) · [Release notes and checksums](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/tag/v1.0.1-beta.3)

Both DLLs are unsigned and may be blocked by Windows policy. Back up worlds before testing. Two-player synchronisation, PvP and replay exports still need verification. Performance varies with resolution, shaders and scene complexity.

## Shader downloads

**Upgrading?** Replace the client and the shader ZIP together. Keep your configuration files. In ModMenuBE, use **Ocean → Rain splash limit** to adjust the default of 10 impacts per tick.

Choose one ZIP for **3LR distant terrain and Physics Pro Advanced water**.

Choose the column matching your client version.

| Shader | Stable v1.0.0 | Preview v1.0.1-beta.3 |
| --- | --- | --- |
| Bliss 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Bliss_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Bliss_3LR_Physics_Pro.zip) |
| Complementary Reimagined 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Complementary_Reimagined_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Complementary_Reimagined_3LR_Physics_Pro.zip) |
| Complementary Unbound 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Complementary_Unbound_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Complementary_Unbound_3LR_Physics_Pro.zip) |
| Spooklementary 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Spooklementary_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Spooklementary_3LR_Physics_Pro.zip) |
| Solas 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Solas_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Solas_3LR_Physics_Pro.zip) |
| Photon 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Photon_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Photon_3LR_Physics_Pro.zip) |
| Derivative 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/Derivative_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/Derivative_3LR_Physics_Pro.zip) |
| MakeUp Ultrafast 3LR | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/MakeUp_Ultrafast_3LR_Physics_Pro.zip) | [Download](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/MakeUp_Ultrafast_3LR_Physics_Pro.zip) |

Keep the ZIP intact in `mods/arke/shaderpacks/`. Select it in Arke, enable Ocean Physics and restart Minecraft. These are client downloads. The test setup used Arke 0.1.9 and LLLayerRidge 0.1.3-beta.1.

[Preview checksums](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.1-beta.3/SHA256SUMS-Physics-Pro.txt) · [Stable checksums](https://github.com/fABsonSwitch/fABsPhysicsPro/releases/download/v1.0.0/SHA256SUMS-Physics-Pro.txt)

All eight packs were checked in clear weather and rain in an Overworld ocean scene on an RTX 2080 Ti. Bliss has the most testing and remains the recommended choice for the extra liquid and debris rendering passes. The other seven packs focus on waves, foam, ripples and distant terrain. Foam visibility, rain, underwater lighting and boat interiors can vary. Spooklementary has dense fog in rain. Derivative uses Physics Pro’s water simulation in place of its own. Other dimensions, graphics presets and hardware still need testing.

**Why does Advanced water need a compatible shader?** Physics Pro calculates the waves. Each shader decides where the water surface sits and how to light it. These adaptations connect the wave data to each pack’s water geometry, reflections, foam and distant terrain. A different shader or even a newer revision can change those connections.

**Credits** · [Bliss 3LR (Chocapic13' Shaders edit)](https://github.com/X0nk/Bliss-Shader) by X0nk, based on [Chocapic13’s shaders](https://www.curseforge.com/minecraft/customization/chocapic13-shaders). Thanks to the original authors of [Complementary](https://www.complementary.dev/), Spooklementary, [Solas](https://modrinth.com/shader/solas-shader/version/3.10), Photon, [Derivative](https://www.curseforge.com/minecraft/shaders/derivative-remastered/files/10283166), MakeUp and LLLayerRidge. Each pack retains its own terms.

### Enable Advanced water

[Check for flat water and review the test setup](reference/ADVANCED-WATER-CHECKS.md)

For the eight ready-to-use downloads, follow the instructions above. To prepare your own supported shader packs instead, follow these steps.

1. Install Arke, select a supported original shader ZIP and close Minecraft.
2. Download and extract the [matching source archive](https://github.com/fABsonSwitch/fABsPhysicsPro/archive/refs/tags/v1.0.0.zip). In PowerShell, open the extracted folder containing `common.lua`. Set the path below to your instance's `mods` folder. Move any existing `water-library` to a backup location first.
3. Run the following with Python 3.13. The tool scans your originals and writes a new library.

```powershell
$mods = "C:\Path\To\YourInstance\mods"
python tools/prepare_water.py "$mods\arke\shaderpacks" "$mods\fABsPhysicsPro\water-library"
```

4. For the optional seafoam texture, append `--foam-jar "C:\Path\To\your-v190b.jar"` to the Python command using your own copy of Physics Mod Pro. Keep the generated library private. The texture is absent from both downloads.
5. Launch Minecraft with Ocean Physics enabled. After switching shaders, restart Minecraft for automatic selection. Check the Water library entry in the LeviLamina log.

### Classic water

The [experimental ocean exporter](reference/BLISS-OCEAN.md) adds moving waves to a separate local copy of Bliss 2.1.2 3LR. The client supplies sea-level water depth and overhead clearance to the selected pack. The DLL alone still uses the original water surface. The tick-clock export also moves boats and their passengers and adjusts the underwater view. Use `--hull` to keep nearby boat interiors visible in the water pass. This option has been checked with regular and chest oak boats.

[Integration guide](reference/INTEGRATION.md) · [Feature coverage](reference/COVERAGE.md) · [Java reference run](reference/FABRIC-RUN.md) · [Build instructions](#native-builds)

## Block gravity

Minecraft keeps its usual gravity rules by default. Sand and gravel still fall. Breaking a support under a wooden floor leaves the floor in place. The dynamic block editor controls moving parts such as vines and doors. It cannot enable structural collapse.

[Experimental collapse](reference/BlockDebrisBlastCollapse.md) requires the host to opt in for a specific world, dimension and region. Neither download includes an enabled collapse profile.

## Installation

Choose **client** for LeviLauncher, including when you host a world from the game. Choose **server** for a Windows dedicated server. Each player needs the client mod for visual effects. Installing the server build alone cannot add those visuals to connected players.

Close the game or server and extract the matching ZIP into its `mods` folder. The installed folder should be `mods/fABsPhysicsPro`. Client and server DLLs have different targets. Use only one per installation. On the client, open ModMenuBE with F8 to change settings, or edit the JSON files under `mods/fABsPhysicsPro/config/` while the game is closed. Keep that directory when updating. **ModMenuBE is required to customise settings in-game.** Physics Pro can run with the default settings without it.

LeviLamina loads spray, rain, snow and dust automatically from `mods/fABsPhysicsPro/resource_packs/PhysicsPro/`. If you previously activated the effects pack manually, deactivate that copy to avoid duplicate definitions. The DLL falls back to built-in effects when a definition is missing. Set `oceanParticleAlpha` in `water-effects.json` to control spray opacity. The default is 0.5.

If you have a compatible v190b archive, you can build a local version of the effects pack with the original spray textures. Extract it in place of the bundled PhysicsPro pack, keeping the manifest at the same path. Keep it private.

```powershell
python tools/export_effects.py "PhysicsPro-Local.mcpack" --local-jar "path/to/your.jar" --signals
```

For the optional [splash audio pack](reference/WATER-AUDIO.md), enable the separate pack and set `localSplashPack` to `true` in `water-effects.json`. The volume multiplier is `oceanSplashVolumeNew`. Audio can play with spray turned off.

### Updating a local installation

Back up your settings and any custom effects before updating. The bundled effects replace matching files inside `resource_packs/PhysicsPro/`. If you use a locally generated effects pack, rebuild it against the new version and replace the whole effects folder to avoid mixing versions. Keep the original shader ZIPs in Arke. Rebuild the Advanced water library after a version change. Until the library matches, Physics Pro switches back to the original shader.

## Wearables

With a cloth library installed, open **F8 → fABsPhysicsPro → Config → Wearables** in ModMenuBE. Scroll down the left column to find the tab. Choose **My player**, select an item for a slot, then press **Done**. Press **F5** to see your outfit. Select **None** to remove a piece. An elytra must be equipped for wing replacements to appear.

Changing an outfit takes effect in the current world. Changing **Cape physics** in **Cloth** or **Quick setup** requires restarting Minecraft. Imported models and textures are separate from the mod. Limb replacements and outfits on other players are still being tested.

## Liquid streams

With the effects pack active, crouch with a stick and use it on the face of a block. Use the same face again to stop the stream. These particles are local to your client and disappear on world exit. They do not place water blocks.

In `config/liquids.json`, `liquidPhysics` enables the simulation and `cpuParticleBudget` limits live droplets. The default of 3,072 supports one short drop into water. Longer falls or several streams may exhaust that budget. For longer pours, raise **Live droplet limit** in ModMenuBE and restart. At the default flow rate, 20,000 allows one continuous stream to finish its full lifetime. Higher limits increase CPU load. The number of droplets drawn per frame is capped separately. Version 2 adds `quickUseMouseButton` for short clicks. Set it to 0 if you remap the default right mouse button. Older settings load without rewriting the file.

The [liquid shader exporter](reference/LIQUID-RENDER.md) adds depth shading to supported local Bliss exports. The ordinary effects pack uses individual droplets.

## Water detail

The [FFT exporter](reference/FFT-GPU.md) and [layered ripple exporter](reference/RIPPLE-LAYERS.md) work with a local copy of Bliss 2.1.2 3LR. Select the exported pack in Arke and restart Minecraft before entering a world. The client ZIP includes the ripple and liquid particle definitions. Other shaders need their own adapters.

For finer water surfaces, turn on `oceanTessellation` in `config/ocean-detail.json`. The distance defaults to 64 blocks. Leave it off if you see gaps or frame drops. See [water mesh tests](reference/OCEAN-SUBDIVISION.md).

Under **Ocean** in ModMenuBE, **Rain splash particles** adds droplets where rain hits water. It starts on for new installations. Existing settings are preserved. **Rain ripple probability** controls the separate rings on the surface.

**Enhanced seafoam** brightens daylight whitecaps with the Advanced Bliss 3LR adapter, foam texture and effects pack. Switch it off to use the original lighting.

## Client effects and mod integrations

[Wind API v1](include/WindApi.h) lets both client and server sample the Overworld wind field for a supplied tick, position, rain and thunder. The client also exposes live camera wind, roof exposure, gain and pitch. Optional [wind audio](reference/WIND-AUDIO.md) requires a local sound pack and a positive `windVolume` in `wind-audio.json`. The default is off.

[Surface API v1](include/SurfaceApi.h) returns up to 512 representative rain, snow and dust particles per frame, plus ripple impulses. Use `surface.json` to control opacity and water impacts. A mod drawing its own weather can disable `nativePrecipitation` to stop the bundled emitter.

The client computes snow deformation beneath nearby living actors every two ticks. [Snow API v1](include/SnowApi.h) exposes changed density records to renderers. New installations have `renderSnow` enabled in `snow-render.json`. The simulation leaves blocks, collisions and saves untouched. In `snow.json`, `snowPhysics` and `snowTracks` default on. `snowTrackDistance` defaults to 48 and `snowTrackEntities` to 6. `snowQuality` selects two samples per axis with 0 and four with 1.

Rain, snow and desert dust follow local conditions. New installations enable replacement precipitation. Set `replaceStockPrecipitation` to `false` in `weather-overlay.json` to restore Bedrock precipitation. In `weather.json`, `weatherParticles` controls the effects and `extraParticlesPerTick` limits the fallback emitter. Set it to zero to disable emission. See [wind and weather tests](reference/WEATHER-FIELD.md).

Sprinting actors can kick up debris on loaded solid ground. The client creates a separate `debris.json` with `sprintingPhysicsParticles` enabled and `blockPhysicsRange` set to 96 blocks. Set the range to zero or disable the switch to suppress these effects. The range uses the camera actor's eye position.

The client adds visual splashes around moving boats and radial bursts when actors enter water. The faster an actor hits the surface, the stronger the burst. Loading into water or continuing to swim does not trigger another entry burst.

Wakes now respond to simulated waves. The client reads nearby still water, overhead clearance, rain and lightning. A simulated hull rises and falls with the waves. When the hull loses contact, its wake pauses. A hard return can cause a larger burst. These effects leave the physical boat and its passengers in Bedrock's control.

The client recognizes Bedrock boats and chest boats by their built-in actor types and accepts named custom boat types through [Boat API v1](include/BoatApi.h). Both DLLs also expose [Wave API v1](include/WaveApi.h) for ocean sampling. The dedicated server has no particle or movement logic. Neither target changes passenger movement, collision, buoyancy or network state.

With the tick-clock export, nearby actors follow the water. Set `oceanStickyEntities` in `buoyancy.json` to follow the surface directly. The default adds inertia.

Set `oceanAdjustHitbox` in `targeting.json` to shift block targeting with the waves. The default is off. This setting applies to the local player's view ray. It does not change physical collision or reach.

The client creates `config.json` in its LeviLamina config directory. Version 1 has two switches, `oceanPhysics` and `oceanParticles`, both on by default. Turn off `oceanParticles` to keep custom boat poses without extra splashes. Turn off `oceanPhysics` to disable the client ocean simulation. Snow, weather, wind and sprint debris have separate settings. Re-enable the mod after edits. Registration and standalone sampling stay available. An unreadable file or unknown version blocks enablement to preserve the existing file.

## Current limits

Playback is optional. The client reads the [Playback SDK](https://github.com/wo55555/playback-sdk) to detect pause and seek events. A seek clears temporary physics objects. Earlier object positions are not stored in the recording. Smoke and debris after timeline edits are still under test.

Water depth checks cover loaded, stationary water. For the tests with Arke and Bliss 3LR see [wave detail](reference/FFT-GPU.md), [boat spray](reference/BOAT-SPRAY.md) and [ripple layers](reference/RIPPLE-LAYERS.md). Other shaders need independent testing. The server package exposes integration APIs. It does not run the client renderer. Local mob death physics is on for new profiles. Set `ragdolls` to `false` in `mobs.json` to turn it off. Multiplayer behaviour and cloth clipping are still being tested.

[Feature coverage](reference/COVERAGE.md), [Java defaults](reference/DEFAULTS.md) and [verification](reference/NOTES.md) describe the private Java inputs, implementation differences and outstanding checks. No Java binaries or assets are required to build or use the DLLs.

## Native builds

The starting point was the [official template](https://github.com/LiteLDev/levilamina-mod-template/tree/82f3e2a1eab40c519eba0ed3427e8e779e6d99c3). [CC0](Template-CC0.txt) covers the template. Client and server share `common.lua` and compile into separate target directories. Each has its own platform setting and manifest.

Use PowerShell 7 from a Visual Studio x64 developer shell with xmake, clang-cl and llvm-readobj on PATH. From the project root run the following.

```powershell
./tools/Test.ps1
foreach ($side in "client", "server") {
    Push-Location $side
    try {
        xmake f -P . -y -p windows -a x64 -m release --target_type=$side
        if ($LASTEXITCODE) { throw "Configure failed" }
        xmake -P . -y -j 2
        if ($LASTEXITCODE) { throw "Build failed" }
    } finally { Pop-Location }
}
./tools/Package.ps1
```

For the verified offline build, dot-source `./tools/LocalSdk.ps1 <tool-root> $side` inside the loop before Push-Location in a fresh VS shell. The tool root contains xmake, llvm and xg/.xmake/packages. This reads installed package metadata, headers, libraries and tools, and stages xmake rules and local paths in this project's ignored build folder. Leave FPP_LOCAL_SDK unset for normal xmake dependency resolution.

The packager validates the architecture, expected DLL exports, imports, manifest and ZIP entries. It writes separate client and server ZIPs to `dist/` along with a versioned checksum file such as `SHA256SUMS-1.0.0.txt`. Both archives contain the manifest, icon and DLL under `fABsPhysicsPro/`. Only the client ZIP includes `resource_packs/PhysicsPro/`. Neither ZIP ships a world, shader pack or user config.

## Integrating a future boat mod

Include `include/BoatApi.h` from a Windows x64 native mod. Resolve the API only while the provider is loaded and enabled. Use an optional dependency for load order, and keep the boat mod functional if the provider is absent. Resolve the DLL and API again after a reload.

```cpp
#include <windows.h>
#include "BoatApi.h"

FppBoatApiV1 const* findBoatApi() {
    auto module = GetModuleHandleW(L"fABsPhysicsPro.dll");
    if (!module) return nullptr;
    auto get = reinterpret_cast<FppGetBoatApiFn>(
        GetProcAddress(module, "fABsPhysicsPro_GetBoatApi"));
    auto api = get ? get(FPP_BOAT_ABI_V1) : nullptr;
    return api && api->size >= sizeof(FppBoatApiV1) &&
           api->version == FPP_BOAT_ABI_V1 ? api : nullptr;
}
```

Register each full lowercase entity ID with `api->register_type("example:skiff")` on enable. Keep the returned nonzero handle and call `api->unregister_type(handle)` before the provider or consumer is disabled. Zero means the ID was invalid, reserved, already registered or unavailable. Never retain pointers or handles across a provider unload. Use `classify` to distinguish vanilla, registered and unknown IDs. Vanilla IDs cannot be overridden. A different consumer can register a released ID.

The registry is process-local and synchronized. Register independently on each client that needs to render custom splashes. A server registration does not propagate. The API never passes game pointers, callbacks, C++ containers or allocations between DLLs. This v1 table is frozen. Changes to the contract require a new API version.

## Reading a live boat pose on the client

For a custom boat renderer, use the [Boat Pose API v1](include/BoatPoseApi.h) to share the client's water sampling, wave clock and motion. This works for eligible vanilla boats and registered custom types. It does not change vanilla models. Resolve the getter again after a provider reload.

```cpp
#include <windows.h>
#include "BoatPoseApi.h"

bool readBoatPose(uint64_t runtimeId, float partialTick, FppBoatPoseV1& out) {
    auto module = GetModuleHandleW(L"fABsPhysicsPro.dll");
    if (!module) return false;
    auto get = reinterpret_cast<FppGetBoatPoseApiFn>(
        GetProcAddress(module, "fABsPhysicsPro_GetBoatPoseApi"));
    auto api = get ? get(FPP_BOAT_POSE_ABI_V1) : nullptr;
    return api && api->version == 1 && api->size >= sizeof(*api) &&
           api->read(runtimeId, partialTick, &out);
}
```

Use the current client runtime ID. A partial tick from 0 to 1 blends the previous and current vertical offset in blocks and tilt angles in radians. Vertical velocity and airborne state come from the latest completed tick. Apply the result once in the custom model's rendering transform. Leave the model unchanged if the read fails. Never write the visual result into networked position or motion. The server DLL does not export this client-only API.

## Sampling an ocean for a custom boat

Resolve `fABsPhysicsPro_GetWaveApi` as `FppGetWaveApiFn` with version `FPP_WAVE_ABI_V1`. Follow the same size, lifetime and version checks as for the boat registrar. Each world needs one caller-owned state. Initialize it once, then advance once per simulation step with elapsed seconds and normalized rain and thunder levels. Sampling is read-only and can run concurrently on immutable snapshots. Do not advance separately for each boat.

```cpp
// 'waves' points to a verified FppWaveApiV1 table.
FppWaveStateV1 state{};
if (!waves->initialize(&state)) return;
// On each simulation step
if (!waves->advance(&state, elapsedSeconds, rainLevel, thunderLevel)) return;
// At each hull sample point in a known water column
FppWavePointV1 point{x, y, z, anchorX, anchorZ, topWaterBlockY, localWeight};
FppWaveSampleV1 water{};
if (!waves->sample(&state, &point, &water)) return;
if (water.contact == FPP_WAVE_INSIDE) {
    // Read water.offset and water.normal_x/y/z for the boat's presentation.
}
```

Use the same integer anchor and weather state for all boats sharing an ocean. Coordinates are in blocks. Supply a nonnegative local wave weight from the water mask. A weight of one requests full amplitude. The raw height is relative to the still water surface. The offset includes vertical attenuation. A force vector reports Java contact direction only. The consumer remains responsible for converting it to motion. There is no built-in network synchronization or automatic connection to rendered water.
