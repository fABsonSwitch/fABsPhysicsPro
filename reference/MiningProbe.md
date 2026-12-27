# Mining particle diagnostics

In both supplied v190b 26.4 loaders, `MixinClientLevel` queues the crack body before cancelling the original particle call. It cancels the destroy effect for a non-air particle-mode block or when Minecraft block break particles are disabled. Bedrock's directed level event reaches the mod before its chip is validated and admitted on a client tick. Cancelling a level event could also remove the sound, and a failed admission could leave no feedback.

The 26.60.14 client SDK marks `LevelRendererPlayer::_crack`, `_addTerrainEffect`, `$addTerrainParticleEffect`, `$levelEvent` and `ParticleEngine::instance` as MCNAPI. The exported `getDestructionParticlesTexture` provides UVs and takes no block position, face or action. It cannot identify a safe cancellation point by itself. The dev.64 event-scoped checks saw no matching manual emitter, new-engine or Level terrain particle call during one destroy event.

## Isolated client check

1. In a disposable client instance, place an empty `mining-probe.enabled` in the mod's config directory before startup. Keep block debris active. Confirm the log reports a successful destruction UV hook. Without the marker the probe installs no hook or extra publishers.
2. Enter a disposable Survival world. After the first few ticks, mine ordinary stone slowly from each face. Interrupt some attempts, then complete a single break. Record visible chips, progressive cracks, hit and break sound, block removal and the dropped item. Leave the level to flush aggregate counts.
3. Repeat with crack chips off and then with a full or zero object budget. Keep the same tool and block. Use a separate session for unrelated sprint dust and an explosion. Compare whether directed and destroy events have distinct texture or terrain signatures. Remove the marker before restarting the normal client.
4. Check the existing mining counts for valid and admitted chips. Combined sound and destroy events must always keep their sound. No particle filter is installed by this diagnostic.

## Reading the log

The groups are directed cracks (3603–3608), generic cracks (2014), destroy (2001), silent destroy (2021) and other traffic. Each line shows event count, events containing a destruction UV query, total UV queries, terrain publisher calls and matching floored block positions. Other includes unscoped queries and unrelated events. No positions or block identifiers are logged.

Front and back subscriptions delimit synchronous event delivery on the same thread. Nested events use independent windows, with overflow counted separately. Discard attribution if the overflow or unbalanced count is nonzero. A zero count does not rule out work outside the publisher, on another thread or through another rendering path. Texture queries do not establish particle visibility. A supported particle-only submission point and positive replacement admission are still needed before suppressing duplicates.

`tests/mining-windows.cpp` checks negative coordinates, nesting, unrelated events, overflow, mismatched exits and stale sessions. The observer and staged integration were syntax-checked offline. No game observation is implied.
