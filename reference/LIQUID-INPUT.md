# Liquid source controls

Both supplied v190b 26.4 loaders have the same `physics/liquid/LiquidSourceInput.class`. Java polls the mapped use action in `PhysicsUpdater`, arms again on release and accepts one transition while in the active level with no screen open. It requires crouch and a stick in either hand. The native adapter preserves the original game action and uses the client hit.

The pinned LeviLamina client exposes `MouseInputEvent` with `actionButtonId` and signed `buttonData`. Its `MouseAction` header defines right button 2, up 0 and down 1. The optional `quickUseMouseButton` capture supports button IDs 1, 2, 3, 5 and 6. Value 0 leaves only normal game input. ID 4 is a wheel delta and cannot supply a reliable release. Remapped actions use the normal input path unless configured explicitly.

`LiquidUse` captures physical presses after the first valid gameplay tick. It verifies the local player, dimension and UI gate again at consumption. The client checks crouch and stick on the current tick. A matching release rearms immediately, including between two adjacent sampled down ticks. Repeated down reports and cancelled presses produce no additional edges. A held action or GameMode callback in the same tick supplies no extra toggle. Up to eight distinct taps per tick use a single current hit and do not advance simulation time more than once. The adapter cannot recover events never delivered by the platform, items switched away or crouch already released before the next tick.

The dev.48 report saw two recorded presses and two toggles during five short attempts. It cannot establish which stage missed the others. The new aggregate counters compare accepted edges, current-tick crouch, stick eligibility, duplicate reports, cancelled presses, overflow and native actions. No key values or mouse coordinates are recorded.

## Toggle crouch

The pinned `Actor::isSneaking()` reads `ActorFlags::Sneaking`. This tests the player's active posture and remains independent of whether the physical sneak key is still held. `MoveInputState::Flag::SneakToggleDown` and `SneakInputWasPressed` are input transitions. A second toggle can turn crouching off. The portable tests use explicit posture values and do not verify live toggle timing. If an accepted edge fails the crouch gate, compare the actor flag with `MoveInputComponent::Flag::Sneaking` and `ClientInputHandler::mIsSneaking` on that level tick.

The block-specific `GameMode::$useItemOn` signature includes the block, face and `isFirstEvent`. This could preserve the exact hit for a subsequent tick if movement changes the aim. The current path uses `$startBuildBlock`, `$useItem` and `mInteractActive`, coupled with the removable LL mouse listener. The SDK's InputHandler registration calls have no matching unregister in the pinned header.

`tests/liquid-use.cpp` passed 12,250 simulated taps at 50 phase offsets with durations from 1 to 49 ms. It also exercises menu and world transitions, release and press within one tick, duplicate reports, alternate game actions and overflow. The existing liquid solver regression passed. These checks do not establish delivery by the live client.

For live verification, enter an isolated world with no remaining sources. Keep a stick selected, toggle crouch on, release the sneak key and aim at the same exposed solid face. Five short presses should leave one source. One held press should remove it exactly once. Toggling crouch off should prevent a new source on use. Compare actions with the diagnostic counters after leaving the level. Menu clicks must leave the source state unchanged.
