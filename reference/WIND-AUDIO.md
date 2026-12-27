# Wind audio

## Source and separate private pack

Both supplied v190b Minecraft 26.4 JARs map `physicsmod:wind` to exactly one mono Vorbis SFX. It has 2,776,095 samples at 44,100 Hz, or 62.95 seconds. tools/export_wind_audio.py validates both the event and the exact 773,256-byte recording before building a separate private client resource pack. It never executes the JAR, extracts unrelated files or overwrites an existing destination. Do not distribute the pack or recording with the public source or DLLs.

```powershell
python -B tools/export_wind_audio.py <supplied-jar> build/audio-test/fABsPhysicsPro-Wind-Local.mcpack
```

The two loaders yield byte-identical local packs. The local SHA-256 is `9dac51c667794795895630a49cc2589106896cf459963e12cb32b6b91e87a2b5`. Bedrock resolves `fabsphysicspro.weather.wind` under the weather category. The clip uses [non-directional sound settings](https://wiki.bedrock.dev/concepts/sounds.html#is3d) and avoids streaming so local seeks can be tested. Use wind-audio.json with windVolume 1.0 to match the supplied profile after activating the private RP. The local configuration defaults to 0 so absent assets do not trigger playback attempts.

## Java and Bedrock behavior

Both loaders have matching WindSoundInstance bytecode. MixinLevelExtractor stops the previous level's loop and starts a relative, unattenuated, continuously looping WEATHER sound. Each sound tick samples distance to the nearest exposed column in a six-block horizontal disk and computes a 3D gap below a roof. A listener above the local height gets full exposure. This differs from the object barrier used for debris and smoke.

WindEnvelope supplies the existing 5% gain and 7.5% pitch interpolation. SoundParameters applies the nonnegative windVolume multiplier afterward, limits gain to [0,1] and pitch to [0.5,2]. The camera ABI keeps its unmultiplied values. The client applies windVolume only for playback.

On pinned 26.60.14, registerLoop takes an opaque LoopingSoundState and direct gain/pitch setters require an opaque ServerSoundHandle. Weather.cpp instead passes a typed PlaySoundOptions aggregate with an explicit starting position to SoundEngine.play. WindAudio keeps one local voice, stops that voice before retuning, preserves an estimate of the source phase using the last requested pitch and replays after natural completion. It stops at zero gain, dimension change, loss of camera or weather, and scene cleanup. There is no persistent audio callback or global channel modification.

The design uses a four-tick retune interval, gain tolerance 0.02, pitch tolerance 0.025, silence cutoff 0.001 and five-second failed-start retry. These are Bedrock adaptation choices. The platform does not expose continuous gain/pitch control for a local numeric handle. Seek precision, clicks on retune, category mixing, the interpretation of a failed play result and actual loop continuity require listening tests. A stopped or paused audio device may lose synchronization with the level tick clock.

## Tests

- tests/test_wind_audio.py with both supplied JAR paths passes five tests, including wrong-asset rejection, exact audio and event checks, non-overwrite and loader agreement.
- tests/wind-audio.cpp with MSVC C++20 /W4 /WX /fp:strict checks phase wrap, mute, restart, invalid input, independent level changes, failed pack startup and 1,200 synthetic ticks. The synthetic scene requested 64 starts and maintained a maximum of one voice.
- src/client/Weather.cpp passes clang-cl /Zs /W4 with the pinned headers. No live audio conclusion follows from this.
- For client verification, listen in a fixed position through clear, rain, thunder and clearing. Repeat under a deep roof, beside a doorway, outdoors and while walking. Check the full 62.95 s source boundary, world reload, disable, missing pack and weather slider. Confirm no overlapping loops or stuck wind and compare pitch changes and gain transitions with the supplied Fabric profile.
