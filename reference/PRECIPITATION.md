# Rain, snowfall and desert dust

## Reference and adaptation

The supplied v190b Fabric and Forge 26.4 archives have matching bytecode for WeatherParticle, RainParticle, SnowParticle, DustParticle, MixinWeatherEffectRenderer and MixinWaterDropParticle. MixinClientLevel uses different particle providers on the two loaders. Both choose the candidate biome at its X/Z and camera Y, require precipitation or desert, gate against MOTION_BLOCKING height and evaluate warmEnoughToRain at max(height, candidate Y − 14). The local 26.4 Biome class uses a temperature threshold of 0.15. Bedrock uses Biome.getTemperature with that threshold. Its altitude model and climate flags may differ. Bedrock additionally checks loaded chunks, sky and air.

Java constructs each particle one launch step ahead. Rain overrides gravity to zero and all damping to one. Snow and dust subtract 0.002f vertical speed before each later move and then multiply horizontal speed by 0.999 and vertical speed by 0.98. The simulation retains the 14-block radius, 200–399 ticks, existing local population limit and separate CPU collision tests. No new particles are spawned while clearing below the density threshold. Existing drops age out. Java also permits a configured dynamic vine exception on collision, which is absent here.

The portable precipitationPose helper converts two successive positions into Java's rain-facing rotation. A renderer must supply a stable random twist per drop. Surface API v1 does not store that value. Snow and dust follow the camera. The current RP uses [Bedrock billboard modes](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/particlesreference/examples/particlecomponents/particle_appearance_billboard?view=minecraft-bedrock-stable) with X aligned to rain velocity or camera-aligned for snow and dust. The exact Java twist and normal flip remain outside this path.

## Local resource pack

With nativePrecipitation enabled, client/Weather.cpp queries each used effect once per tick and emits a single corresponding effect for each accepted scene launch. A missing effect selects only its built-in fallback. Turning nativePrecipitation off keeps simulation and the Surface API and suppresses both visual paths added here. The DLL does not hide the stock Bedrock weather layer. Java cancels that layer while weatherParticles is enabled.

The pack uses only built-in texture names. Rain streaks and dust use textures/ui/white. Snow samples white elements on row 11 of the 128×128 textures/particle/particles atlas. Color, opacity, dimensions and coverage adapt measurements from the supplied sprites without distributing their art. Material tint and lighting still need in-game comparison, especially if a higher-priority pack replaces the atlas.

The optional birth snapshot from WeatherScene.launch carries the actual ARGB, position, velocity and lifetime. The emitter gets blocks per second and a predicted duration limited by the radius around the camera at launch. Bedrock [dynamic motion](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/particlesreference/examples/particlecomponents/particle_motion_dynamic?view=minecraft-bedrock-stable) keeps rain velocity constant. Snow and dust use time-varying acceleration equivalent to their per-step velocity change at 20 Hz. Render integration, fluid and terrain collision may differ. Bedrock receives no later per-particle updates from Level.addParticleEffect. The independent CPU path continues to generate water ripple events.

## Renderer checks

1. With the pack active, confirm all three identifiers resolve and inspect content logs for texture, script or component errors. Test multiple concurrent rain and snow particles for independent velocity, brightness and lifetime.
2. Use one camera framing in rain and thunder, watching streak alignment from several directions. Repeat at zero rain opacity, nativePrecipitation off and with the RP absent. Identify stock rain separately and check that a missing effect only invokes its own fallback.
3. Compare overhang, closed roof, open edge, solid ground, lake and moving camera. Look for drops crossing roofs, surviving below water, or ending well away from the CPU ripple. Record frame cost during storms.
4. Cross a cold biome boundary and climb through a high-altitude transition. Verify drift and opacity against snow only. In desert, compare dust motion during rain and thunder and time the decay after clearing.
5. Repeat with stock graphics and Bliss. Verify particle visibility, tint and depth against both water surfaces. These are pending runtime checks.

MSVC x64 C++20 /W4 /WX /fp:strict passed weather, weather-field, surface, storm and precipitation, including 1,861 synthetic weather ticks, 3,600 water contacts, 4,096 rotations, opacity, velocity, lifetime and UV mapping. Pinned client headers passed clang-cl /Zs /W4. All three JSON files parsed and their identifiers, Molang bindings, velocity arrays, expiry settings and vanilla texture references checked locally. None of these checks exercises the game renderer.
