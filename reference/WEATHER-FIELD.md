# Wind field and weather transitions

## Evidence

The supplied Fabric and Forge v190b 26.4 JARs have matching disassembly for WeatherDomain, IRigidBody, SmokeParticle, VerletSimulation, WindConstraint and WindSoundInstance. The two MixinClientLevel spawn paths use different particle providers with the same weather math. The supplied Fabric profile has 0.1 clear, 1.0 rain, 1.4 thunder, particle counts 5 and 2 and wind volume 1.0. The matching local Minecraft 26.4 Level.getThunderLevel interpolates its raw thunder value and multiplies it by getRainLevel. WeatherDomain and the particle spawner sample both ramps at partial tick 1.

## Using WeatherField.h

- Call `weatherField(config, rain, lightning, ThunderInput::Raw)` for independent [0,1] rain and lightning ramps. If the source already multiplies by rain, use `ThunderInput::RainWeighted`. Verify the Bedrock source with partial ramps before choosing. A half-rain, full-lightning storm has effective thunder 0.5, strength 0.49996 and density 3. At zero rain, raw lightning contributes nothing.
- The result's `strength` goes to wind audio and precipitation, `physicalStrength` goes to object motion, and `density` feeds WeatherBudget. Java checks windPhysics on smoke, debris and cloth, with separate weatherParticles and windVolume controls. Physical wind disabled still permits rain slant and wind audio. Keep legacy WindApi v1 inputs and semantics unchanged unless explicitly versioned.
- Reuse WindDomain.direction and its eight-update cache. WeatherDomain uses floor(world XYZ) for the key and X, Y and (world tick + partial tick) × 50 ms for the noise. Current client sampling at tick boundaries omits the fractional part. Camera audio uses windExposure on ordinary MOTION_BLOCKING height and the existing WindEnvelope. Do not use WindShelter for audio or precipitation.

## Local object force

Own a WindShelter per active client world on the level thread. Call `begin(worldId,tick,cameraX,cameraZ)` once per update. The safe default caches for one update. Pass true as a fifth argument only with reliable block change and unload handling. In that mode call `blockUpdate(x,y,z)` on every changed block and clear on chunk unload. Changes at or above a barrier invalidate the column. Every eighth update drops entries farther than 130 horizontal blocks. Fixed direct mapping bounds storage at 2,048 columns by default and collisions only cause rescans.

Call `strength(field,x,y,z,column,cell)` using floored world coordinates. Supply a loaded-column reader returning optional WindColumn {minY,maxYExclusive,motionHeight} and a block reader returning optional WindBlock {air,leaves,fullCollision,sturdyDown,sturdyUp}. Test support using world-dependent collision and face properties. Air and leaves never block. Full collision or either sturdy vertical face counts. A point at the barrier Y itself is exposed. Empty columns return minY. Missing data produces zero force without caching a guessed result. Reject scans spanning more than 4,096 vertical steps and start inside the buildable range. Budget first-time scans on the level thread, never load chunks for wind.

Apply `windVelocityDelta(direction,localStrength)` once per corresponding dynamic rigid body or smoke update, skipping frozen and kinematic bodies. Java uses a velocity change independent of mass and time step. Cloth consumes local wind through its own constraints. Do not apply this velocity change to players, boats or precipitation.

## Verification

Standalone tests/weather-field.cpp checks 404 ramp samples, altitude and clock variation, leaves, sturdy faces, roof placement/removal, missing data, collisions, reset, 130-block eviction and impulse scaling. MSVC x64 C++20 /O2 /W4 /WX /fp:strict passed. These checks do not establish live Bedrock weather semantics, audio, terrain equivalence or gameplay parity.

## Stock splash isolation

The opt-in weather overlay also filters local RainSplash requests while the active player camera submits stock rain. The hook runs only after the selected view has accepted the replacement pack. It leaves global requests and calls outside the camera rain update untouched. An initial attempt to clear rain positions missed the particle submissions. A test using a contrasting streak colour still showed the blue splash groups on both snow and water.

In the dev.35 test 1,279 views used replacement weather. The log recorded 75,124 filtered stock splash calls with no missing effect ticks. The blue groups were absent in the storm samples on the snow platform and from the boat. This check does not establish rain sound balance, third-party weather pack behaviour or complete coverage in every biome.

## Storm measurements

A local dev.49 diagnostic sampled the camera field at 20-tick intervals during clear weather, rain, thunder and clearing. The first 258 complete samples included 20 ramp readings, 30 fully sheltered readings and camera heights 67, 89 and 161. Strength at the three plateaus was 0.1, 0.4333 and 0.89992005. Recomputing from the raw rain and lightning levels using the v190b formula gave maximum absolute error below 0.000000061. The heading agreed with the measured vector within 0.000025°.

With both weather levels fixed at one, a 13 × 13 solid roof reduced exposure from 1 to 0. Gain fell below 0.001 and recovered on removal. System audio recorded an audible reduction and recovery. This tests the camera field. It does not show that every object uses local shelter or that the pitch is identical in both editions.
