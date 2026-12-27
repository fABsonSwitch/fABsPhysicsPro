# Waterline and interaction · ID 03

[Waterline.h](../src/Waterline.h) contains portable client decisions for classic water. [waterline.cpp](../tests/waterline.cpp) exercises them using the exported v1 wave sampler. For client observations see the test results below.

## Reference observations

The user-supplied v190b Fabric and Forge JARs for Java 26.4 were read as archives and inspected with javap. SHA-256 matched between loaders for the individual MixinCamera, MixinEntity, MixinEntityRenderer, ProxyOceanLayer and WaveFunction class entries. The full OceanWorld classes differ. The 173 nonblank disassembly lines for the two computeYOffset overloads, calculateYOffset, isInsideOceanRange, isInsideOceanWater and getOceanHeight matched in order after normalizing constant-pool indexes. Both ConfigClient initializers enable ocean physics and disable oceanAdjustHitbox and oceanStickyEntities by default.

| Java path | Decision |
| --- | --- |
| MixinCamera.calculateFogType return | Only NONE and WATER may change. Preserve other media, absent worlds, disabled oceans and out-of-range cameras. Query the actual camera position. |
| ProxyOceanLayer.isInsideTextureOceanRange | Require an initialized wave anchor, a surface with texture data, and a registered column at floor(X), floor(Z). The absolute distance from integer layer Y must be at most half the ocean height. For nonnegative delta Y require stored upward clearance strictly greater than the distance. For negative delta Y use stored depth. |
| ProxyOceanLayer.isInsideOceanWater | Compare Y strictly below layer Y + 8/9 + raw wave height. Equality is dry. Neither the geometry bias of −0.001 nor the vertical warp belongs in this comparison. OceanWorld accepts immersion in any qualifying layer. |
| OceanWorld.calculateYOffset | Select the signed warped displacement with the largest absolute value. Equal magnitudes retain the first layer in iteration order. The bilinear texture zeros all taps when the containing column is vertically blocked. A valid column with no wave influence still has a flat waterline. |
| MixinEntity.tick tail | The target uses the entity's current body position. The same vertical integration used by BoatHeave also applies to ordinary entities. Sticky mode advances velocity but replaces offset with the target and clears airborne state. |
| MixinCamera.alignWithEntity return | Add the linear interpolation between previous and current rendered offsets to camera Y. A rider inherits the root mount's heave. Suppress this interpolation when stopOceanDisplacement is set. A special external ship camera can handle alignment separately. |
| MixinEntityRenderer.getBoundingBoxForCulling return | Translate a non-null rendering box by the current offset on Y, independent of oceanAdjustHitbox. Collision, damage and server movement bounds remain unchanged. |
| MixinEntity.pick head | With the optional setting enabled, sample raw warped displacement at the interpolated **direct vehicle** position, or the entity's interpolated body position on foot. Translate the interpolated eye, then add the original view vector times reach. Clip block outlines with fluid ANY or NONE. The external ship compatibility branch can supply a three-axis shift when there is no direct vehicle. |

Searching class entries for oceanAdjustHitbox found only ConfigClient, OceanSettingsScreen and MixinEntity in each loader. The setting has no independent actor-combat hitbox adjustment in these JARs.

## Using the portable path

1. Keep [OceanMask](OCEAN-MASK.md) and the original OceanColumn readings together for each world and layer. Publish after mask.update(). Query only known loaded columns. The minimum clearance used by meshing cannot recover separate upward and downward limits. Use explicit depth and height on the original column when they differ.
2. At the camera position, call waterline::sampleLayer(point, mask, column, api, state, anchorX, anchorZ) once per candidate layer. Supply the original column from floor(X), floor(Z), the existing FppWaveApiV1 table and synchronized [classic state](CLASSIC-OCEAN.md). Combine with Result::add in stable order. Result::fog preserves the native answer when unavailable. The portable adapter treats either unset anchor axis as unavailable.
3. For ordinary entities, sample the body separately and pass Result::offset to EntityMotion::tick once per simulation tick. Supply a published Heave directly for boats already integrated by BoatWater. Use Heave::align with frame alpha for the camera. Evaluate fog after alignment. Never apply both a local and a mount offset.
4. Pick::adjustHitbox defaults to false. Supply the original eye and view at the same partial tick used for the body. blockRay accepts a callback returning the combined Result for its point. On missing data, invalid input or disabled adjustment, nullopt delegates to the original native path. Java repeats the unshifted outline trace when there is no displacement. Native fallback avoids replacing a valid original hit when the cache is unavailable.

The Java classic sampler uses double precision for the 13 height bands with float ocean time and amplitude. The v1 API also computes contact forces. Its contact flag can remain INSIDE in the air above a trough, so only sample.height controls fog. sample.offset supplies the vertical warp for heave and picking. The separate FFT path remains outside this adapter. The optional external ship shift is an input only, with no ship-mod binding.

## Pinned Bedrock client integration limits

The 26.60.14 client headers expose the following observation or comparison points. None has been tested in a running client for this item.

- LevelRendererPlayer::setupCamera(mce::Camera&, float) and LevelRendererPlayer::$setupFog(ScreenContext&, float) are MCAPI. First observe the local player's mCameraPos, mCameraUnderWater, mCameraUnderLiquid, mCameraUnderLava and mCameraUnderPowderSnow around the original setup. Check actual order in both perspectives. Retain lava, powder snow, status effects, and any other media. Changing only a fog flag could leave overlay, camera submersion and transitions inconsistent. The dedicated distance and density selector hooks are MCNAPI.
- For targeting comparisons, IClientInstance exposes getLatestHitResult(), getHitDetectSystem() and allowPicking(). LocalPlayer::getPickRange() is MCAPI. A separate read-only BlockSource::clip can use translated endpoints and ShapeType::Outline with the original actor, distance, liquid mode, filtering predicate and other flags. HitDetectSystem::$evaluate and $_evaluateType are MCNAPI. A general BlockSource::clip detour also sees unrelated movement, camera and simulation queries. Keep the adjustment disabled until a player-only pick route and client/host agreement are confirmed.
- The local Bliss adapter's [ocean clock](../shaders/ocean_clock.fsh) integrates frame time in colortex22. BoatWater advances its own tick state. Independent initialization, pause, reload, weather or anchor differences can make an otherwise correct CPU immersion decision disagree with the visible surface. Verify clock and phase synchronization before changing fog. The terrain channel carries minimum obstruction distance, which alone cannot supply signed vertical gates.

## Verification

An isolated Windows x64 clang-cl build using C++20, /O2, /W4 and /WX linked tests/waterline.cpp, src/WaveApi.cpp and src/BoatApi.cpp. The executable passed. Assertions cover strict boundaries, separate vertical limits, invalid inputs, unloaded data, negative coordinates, zero-weight flat water, competing layers, sticky integration, mount selection, reach, fluid flags and default-off behavior.

At (−1.25, 2.125), anchor (0, 0), layer 62, weight 239/255 rounded to float, ocean height 13 and unit horizontal scale, an independent 13-band calculation yielded −0.31115145135684, +4.10226451834842 and −3.96433473211855 blocks at ocean times 0, 1 and 4 seconds. The v1 samples agreed within 1e−11. At one second, Y 66 is below the unwarped crest even though it is above the warped height. At four seconds, Y 62 is above the trough while the force contact flag remains INSIDE. These are numerical checks, without gameplay or multiplayer confirmation.

For live QA, compare rising and falling crossings with the camera above and below the original plane. Repeat beside a shallow edge, under a ceiling, during a pause and after a shader reload. Compare a fixed block target on foot and while riding, with adjustment off and on, then verify actual server acceptance without increasing reach.

## Bedrock observations, 27 December 2026 UTC

The dev.16 client samples water columns on the simulation tick and checks the actual camera position during fog setup. It leaves lava and powder snow alone. The first test restored the water flags immediately after setupFog and produced a clear view of underwater kelp. In dev.16b the camera flags remained available to later passes. Bedrock recalculated them on the next frame. At 01:16, a fixed camera at Y 62.89 showed underwater fog as a crest passed, then clear air in a trough. At Y 62.67 a trough cleared the view even with both original flags set. These were first-person spectator observations in the isolated world using the generated Bliss 3LR shader.

Across 4,582 local evaluations on LeviLamina 26.60.14, the view followed the player's gaze while the separate cursor could diverge. The default excludes camera heave from hit detection and installs no block clip hook. Enabling adjustment translates the two view outline clips, preserving fluid policy, direction and length. Recheck the MSVC x64 class layout before changing SDK versions.

At 01:51 UTC dev.19b compared native results against segment-box intersection at (616,63,-3544) while alternating adjustment every 220 view evaluations. In the boat, the first four evaluations returned no hit at world load. The next 939 sampled pairs agreed, including 403 adjusted hits and 37 adjusted misses. All 977 sampled pairs on foot agreed, including 67 adjusted hits and 373 adjusted misses. Each pair includes the solid and liquid paths. The temporary stone block was removed. Settings from dev.18 retained their checksum. These checks cover single-layer Classic water with the generated Bliss 3LR pack. Stacked water, other renderers and external ship-camera transforms remain outside this test.
