# ID 08 · Explosion and layered ripple relay

## Reference

Both supplied v190b 26.4 loaders have identical `MixinClientPacketListener`, `OceanRippleImpulse`, `ProxyOceanLayer` and `OceanRippleRenderer` bytecode. The relevant `PhysicsWorld.executeExplosion` instructions agree. A later invokedynamic constant-pool index differs. The inspected `OceanWorld.getOceanLayer` and `spawnLiquidSinkRipple` methods match after normalization.

- The client packet mixin queues the packet center and sets the explosion strength to 5. The physics world checks the fluid state at the floored center. Water with ripples enabled produces a radial impulse of radius max(0.35, 2 × 5), signed strength −1, softness 0.28 and width 0.42. The constructor negates the input strength. Spray generation has a separate particles toggle and up to 200 ray walks, outside this relay.
- Java assigns the impulse to the first stored water column that contains it. Its layer distance gate is inclusive at 2 + half of the 13 × weather × height multiplier. The signed stored depth or air height test is strict. The renderer retains up to three active layers nearest the camera Y, measured from block Y + 0.8888888. A strictly closer candidate replaces the farthest. Existing unselected simulations are released.
- The impulse writer uses camera-relative world coordinates with a top-down orthographic projection spanning ±32 horizontally and ±100 vertically. A normal camera frustum should not determine whether a disturbance behind the viewer reaches the surface. A simulation step lasts 1/60 s with at most five per frame and 480 active steps from the last injection. The existing [kernel](RIPPLE.md) covers the force and propagation math.

## Regenerate and integrate

1. Generate the normal 3LR simulation ZIP first. Classic uses `tools/export_ripples.py --simulation --size 512`. FFT uses `tools/export_fft.py --ripple-size 512`. For ordinary single-layer FFT packs, regenerate from the current exporter to pick up deferred5's 619 clock tag, decoded weather and FFT edge handling.
2. Run `python -B tools/export_layered.py SOURCE_SIMULATION.zip NEW_LAYERED.zip`. The new ZIP retains the original ocean metadata and adds ASCII `FPP-layered` immediately before `FPP-ripples`. This protocol works only with the corresponding native sender. The existing `tools/export_effects.py --signals` particle definition stays unchanged. Keep user packs private.
3. Include [client/RippleEmitter.h](../src/client/RippleEmitter.h) and own one `physics_pro::ripple::Emitter` on the client level tick. For the layered pack call `relay.send(level,camera,events,markerSequence,oceanHeight,onWaterExplosion)` before any empty-event early return. Pass the normal height, including weather, without adding four. The return value counts logical impulses. Each accepted impulse produces three RP markers. Retain the current sender for single-layer packs. Reset the emitter on exit, disable, world loss or switch back to single-layer transport.
4. The callback receives a separate copy of each wet blast after the ordinary input span is consumed. Stage these into a separate bounded output or append them while constructing the next Surface snapshot. Do not mutate a published frame or the input span. The relay already transmits them to the shader. Call `relay.stats()` on the owning thread for notification, wet, packet, invalid-layer, budget and missing-effect counts.
5. The pinned native event path subscribes to the visible level's `LevelEventManager::getLevelEventDataConnector` and filters `LevelEvent::ParticlesExplosion` (2025). The callback queues only copied positions and the level tick checks loaded main or extra liquid blocks. No global hooks, original particle suppression or world mutations are involved. Event delivery, the timing of fluid replacement and waterlogged surfaces still require live checks. This bridge addresses explosion ripples, independent from explosion spray or rigid body impacts.

## Adaptation and limits

The client resolves loaded exposed source columns near each event. Its fallback iterates Y ascending since Bedrock has no Java layer container. It checks neighboring fluid levels, intervening air and signed depth. An unloaded column, unsupported layer or exhausted budget causes a skip. Limits per tick are 32 queued blast positions, 512 logical packets and 8,192 layer cell reads. Blasts have transport priority. The separate public snapshot has its own 512-event budget.

Each marker triple travels two blocks ahead of the actor eye. The first member contains mode, radius, strength and serial. The next two contain X and Z modulo 128 at 1/64 block accuracy and signed water layer Y from −64 to 319. The true origin survives changes in camera position. The shader unwraps against the current camera. It requires matching serial and frame for all three members. A lost sprite drops the entire event. The two sequence banks and 120-frame replay guard are inherited from the original bridge. Sharp camera turns, third-person front view, particle limits or disabled particles may affect carrier visibility.

Seven compute stages select and schedule layers, deposit additive impulses and update up to five substeps. Fields use independent vertical atlas rows, with a clamped guard at sampling and fresh initialization on reassignment. Classic retains its extra sample fade. FFT samples at displaced XZ without that fade. The three field atlases require approximately 9 MiB at 512² or 144 MiB at 2048². The Java reference uses 2048², and smaller test grids change propagation and disturbance structure.

## Verification

- [ripple-relay.cpp](../tests/ripple-relay.cpp) passed strict MSVC C++20 checks on 24,576 triples across all supported heights, including negative coordinates, column filters, distance and camera-independent reconstruction.
- [ripple-relay-gpu.cpp](../tests/ripple-relay-gpu.cpp) builds with MSVC /O2 /fp:strict /W4 /WX /DNOMINMAX. Run `python -B tests/test_layered_ripples.py ORIGINAL_3LR.zip --gpu PATH_TO_EXE`. The local RTX 2080 Ti ran both generated 256² variants under OpenGL 4.6. Marker vertex writes, incomplete triples, replay prevention, nearest-layer eviction and all impulse height texels passed. The test uses isolated compatibility shaders, without Arke's transpiler or a live game.
- The pinned SDK compiled the native adapter in isolation. For live verification, compare a dry and a submerged explosion, two vertically separated pools, four active pool heights with camera movement, and an impact behind the player followed by a quick turn. Record notification, wet and packet counts alongside visuals and frame cost.

## Bedrock field tests

In dev.34 the 128 FFT export with a 512 ripple grid and private effects pack loaded under Bliss 3LR. Two wet explosions and one air explosion produced three notifications and two accepted water events. Water generated 3,600 droplets in total and sent all 3,600. A broad plume was visible on both submerged blasts. The air control showed ordinary explosion smoke alone. The HUD displayed 25 FPS before and after the second plume. This does not capture short frame stalls.

The emitter accepts up to four sources per tick and samples up to 2,000 droplets across those sources. It also limits world reads and shape queries. Water effects for simultaneous or partially unloaded blasts can therefore differ. Layer transitions and the final on-screen impulse texture still need separate checks.

### Active texture check, 27 December 2026

Dev.44 and a private Bliss 3LR test export displayed the three existing 512² ripple fields in the final pass at 3440×1440. Colour sign and gain were changed only in the diagnostic strip. In the ocean layer, thunder produced distinct expanding rings followed by overlap. After clearing, the remaining waves faded to an inactive field. Boat travel and reversal produced moving rings. A submerged explosion produced a large separate ring with visible spray. The air control produced smoke and left the field inactive. A diving player produced a centred impulse, followed by a moving source while swimming.

The client recorded two explosion events, one wet, 867 packets, one unmatched layer, zero over budget and zero missing effects. The unmatched input has no identified source. The observation establishes texture updates, not a pixel comparison of the scene or a live test of stacked pools. [Storm tests](../tests/storm.cpp) also exercise zero and full rain probabilities, the strict 0.5 threshold, disabling ripples and independent splash selection.
