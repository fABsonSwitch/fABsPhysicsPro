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

## Continuous wind on Windows

For continuous pitch changes, install Python soundfile and NumPy locally. Run
**python -B tools/export_wind_audio.py <supplied-jar> build/local/wind.pcm**
and copy wind.pcm to the client mod's config directory. Set windVolume in
wind-audio.json above zero. The export contains private audio and must stay
outside source and release archives.

On Windows the client prefers that recording over the resource pack. It plays
the mono samples through XAudio2 in the Minecraft process, using the default
output device. The main, sound and weather sliders multiply the smoothed wind
gain. A short queue drains when ticks stop. Scene cleanup destroys both voices
and releases the device. This path does not pass through Bedrock's spatial
mixer. Per-device routing and mid-game device replacement remain unverified.

Without the PCM file, the optional resource pack uses the game sound engine.
The engine does not reliably apply seek offsets when retuning this event.
This fallback can restart the clip, so use the PCM export for continuous wind.

## Live check on 26.60.14

In a storm, a temporary roof reduced the recorded mix from roughly 100 to
10–15 RMS units, then removal restored outdoor sound. Short waveform matches
against the supplied Ogg reached 0.77–0.97 during exposed intervals. The
source position advanced from 21.89 s to 51.87 s across 28.6 s of playback.
Measured pitch varied between 1.00 and 1.14. Thunder masked some intervals.
Both supplied loaders produced identical PCM bytes.

## Tests

- tests/test_wind_audio.py with both supplied JAR paths passes six tests with the optional decoder, including wrong-asset rejection, exact audio and event checks, non-overwrite and loader agreement.
- tests/wind-audio.cpp with MSVC C++20 /W4 /WX /fp:strict checks phase wrap, mute, restart, invalid input, independent level changes, failed pack startup and 1,200 synthetic ticks. The synthetic scene requested 64 starts and maintained a maximum of one voice.
- src/client/Weather.cpp passes clang-cl /Zs /W4 with the pinned headers. No live audio conclusion follows from this.
- For client verification, listen in a fixed position through clear, rain, thunder and clearing. Repeat under a deep roof, beside a doorway, outdoors and while walking. Check the full 62.95 s source boundary, world reload, disable, missing pack and weather slider. Confirm no overlapping loops or stuck wind and compare pitch changes and gain transitions with the supplied Fabric profile.
