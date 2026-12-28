# ID 65 · GUI physics

[Portable simulation](../src/GuiPhysics.h) · [Offline tests](../tests/gui-physics.cpp)

**F6** makes the buttons of the pause, start, death and disconnect menus tumble. Press F6 again to return them. You can change or clear the shortcut in ModMenuBE.

## Java behavior

The supplied Fabric and Forge v190b 26.4 archives contain matching MixinAbstractWidget, Box2DUtil, FixtureDef and JBox2D Settings classes. MixinScreen differs in how it recognizes the key press. Fabric checks the bound key value and ignores an unbound mapping. Forge checks the active mapping. Both loaders register F6 by default. The supplied Fabric profile also uses F6. ConfigClient initializes guiPhysics to false and preserves it during the global physics toggle. The setting is absent from the inspected client JSON. The screen handler flips the in-memory flag.

- MixinScreen creates a JBox2D world on demand. Four static boxes 20 units thick surround the screen. Initial gravity is (0, 98.1) in GUI coordinates, with positive Y down. Sleeping is disabled. The renderer advances the world by partialTicks × 0.05 seconds with 15 velocity and 15 position iterations. Every three simulated seconds it samples a uniform angle and a gravity multiplier between 1 and 4.
- MixinAbstractWidget skips PhysicsSettingsScreen. Other rendered widgets get dynamic rectangles centered on their original bounds, density 1, friction 0.2 and restitution 0. Initial angular velocity spans −5 to 5 radians per second and each velocity component spans −50 to 50 GUI units per second.
- Rendering translates and rotates around the widget center. Hover and rectangle tests invert that same transform. Left and top bounds are inclusive. Right and bottom bounds are exclusive. Hover additionally checks visible and active flags.
- Disabling the effect removes the physics bodies and eases center and angle 5% toward the current layout per 1/240 second. The Java termination condition tests the X error twice. The portable version checks both axes against 0.1 and the angle against 0.005 radians.

## Native scope

Screen owns a snapshot of at most 64 rectangles. A caller supplies a new layout on open or resize and explicitly enables motion. Screen::advance accepts elapsed seconds. It limits one call to 50 ms and subdivides longer intervals into steps of at most 1/120 second. Motion uses oriented rectangle contacts, angular impulses, friction and screen boundaries. The custom solver and seeded random stream approximate JBox2D. Contact manifolds, warm starting, time stepping and exact trajectories differ.

Pose::draw maps a point from the original rectangle to the current view. Pose::local inverts it. Screen::target checks eligible widgets in reverse draw order during simulation and return. An inactive screen returns no target so its owner can use normal hit testing. Closing immediately discards the snapshot. Opening rejects duplicate IDs, invalid dimensions, controls too wide to rotate inside the viewport and the settings-screen exclusion. The solver never reads live game pointers.

The native client selects whole button rows and leaves their layout untouched. While physics is active, images and text drawn inside a row are replayed under its pose. The pointer passes through the inverse pose before the native hit test, so rotation, hover and clicks agree. The place a row has left does not react. Keyboard and controller focus follow the native layout. A layout with a button too long to turn inside the window moves upright.

Java applies the effect to every screen except its settings. The native client supports the pause, start, death and disconnect screens when Bedrock shows them with JSON UI. Rows holding text fields, sliders, scroll panels, item or character renderers are left alone, as are clipped rows outside the pause menu. The effect ends when the menu closes, the window is resized or the layout changes.

## Verification

The standalone C++20 test passed MSVC /O2 /fp:strict /W4 /WX. It covers inverse transforms, edge inclusion, visibility and disabled states, contact impulses, velocity bounds, elapsed-time handling, the three-second gravity change, smooth return, invalid layouts, close and resize. Two seeded scenes ran for 900 frames each with finite motion and all rotated corners inside the screen. The portable tests run independently of the game. In Bedrock, verify the moving controls, pointer hover, keyboard focus and F6 return with a world paused.
