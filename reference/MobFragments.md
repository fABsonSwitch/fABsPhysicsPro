# ID 35 · Blocky and fractured deaths

[MobFragments.h](../src/MobFragments.h) · [Portable tests](../tests/mob-fragments.cpp)

## Verified Java behavior

Compared the supplied Fabric and Forge v190b 26.4 JARs. `PhysicsMod`, `Mesh`, `IRigidBody`, `ConvexRigidBody` and `PhysicsUpdater` match byte for byte between loaders. Inspected the JARs as data only.

- `net.diebuddies.physics.PhysicsMod.createParticlesFromCuboids` evaluates each visible model **cuboid**, independently of its bone. The branch uses float volume in blocks cubed from model coordinates divided by 16 before the pose transform. A cube with fewer than six polygons is skipped.
- Mode 1, BLOCKY, retains the entire textured cuboid. At volume at most 0.0001 Java adds six physics points at ±0.01 along the three axes about the first vertex. The visual geometry remains intact.
- Modes 2 and 3, FRACTURED and FRACTURED_BLOOD, skip volume at most 0.0001 and keep cuboids up through 0.04 intact. Larger cuboids select `int(randomFloat * 3)` from `brokenBlocksLittle`. The thresholds compare a float product with double constants.
- For intact geometry the original corner UVs are copied, with two triangles per quad. A cuboid's center is the arithmetic mean of its 24 submitted corners. For a fragment it is the mean of all expanded triangle corners.
- `PhysicsUpdater.updatePhysics` drains `entityBlocks`. `PhysicsWorld.addBlockParticle(PhysicsEntity)` adds each child first and returns the root body. `IRigidBody.applyRandomSpawnForces()` sets only this returned body's three linear velocity components to `(randomFloat - 0.5f) * 9.f`. For fractured geometry the first piece of each cuboid is the root. There is no ragdoll launch, initial angular override or joint. Other pieces start still. Gravity and contacts subsequently act on all pieces.
- `ConvexRigidBody` uses PhysX mass and inertia at density 0.1. `PhysicsWorld.calculateLifetime` samples each part independently as the larger of its animation duration and its lifetime plus random float times variance. Mob settings default to 4 seconds plus up to 3 seconds of variance and a 0.5-second linear shrink. Ordinary non-ragdoll bodies expire at remaining time at most zero.

## UVs and cut surfaces

In `PhysicsMod.createParticlesFromCuboids`, instructions 1571–1832 select the split pattern and calculate polygon UV bounds. Instructions 1968–2605 map fragment coordinates, normals, UVs and color. `PhysicsMod.readBlock` and `unrollMeshIndices` read OBJ position/texture/normal references. `Mesh.calculateMetaData` classifies normals within 0.01 radians of +Z, +X, −Z, −X, +Y or −Y. All other normals are cut faces.

The ordinary Java polygon indices for these six sides are 5, 4, 3, 2, 1, 0. U normally runs from 1 to 0 and V from 0 to 1 when remapped to a polygon's min/max UVs. Reversed cuboid axes can swap the selected sides and flip remapping. An unclassified normal falls back to side 0, with color multiplied by (0.6, 0, 0) only in mode 3. The split itself does not call the joint-blood spawner.

The portable adapter translates OBJ UVs into the captured face's two texture axes. Bedrock texture rotation and mirroring are therefore inherited from the posed quad. The unmodified OBJ texture insets are preserved. The caller multiplies the returned tint by the source and lighting color. This is a Bedrock UV adaptation. Special Java EMF handling and PBR tangents are outside the adapter.

## Client integration

Use `physics_pro::ragdoll::fragments`. Assemble one `Cuboid{faces, size}` per cube with six `mesh::Face` quads in current capture side order Y+, Y−, Z−, Z+, X−, X+. Corners use posed actor-relative positions in blocks. Size is the original positive model dimensions divided by 16 before entity scale. Preserve cube boundaries for multi-cube bones. Any failed bind should leave normal death rendering available.

```cpp
fragments::Model model;
Dynamics simulation;
if (!model.bind(mode, cubes, settings, animation.speed, unitFloat, patterns)) return false;
if (!simulation.initialize(model.rig(), model.seeds(actorOrigin))) return false;
// After advancing dynamics, advance the same simulated interval once.
model.advanceTime(seconds);
if (!model.expired()) {
    model.draw(simulation, partial, [&](mesh::Triangle const& t, Vec tint, float opacity) {
        submit(t, tint, opacity);
    }, animation);
}
```

The callback receives a temporary world-space triangle. `t.source` is a fragment index and `model.parts()[t.source]` holds the input cuboid index, mass estimate, initial lifetime and remaining time. The callback already applies each part's shrink around its own center and omits expired pieces. Texture and material IDs come from the chosen source face. Bind limits are 256 pieces and 4,096 triangles. The disconnected rig has all roots and no joint edges.

## Local patterns and limits

The optional final parameter is a pointer to `fragments::Patterns`. Supply `patterns.load(i, bytes)` with zero-based i and bytes of the corresponding `assets/physicsmod/models/fractures/realistic/physics_shattered_little_{1,2,3}.obj` from a user-provided archive. The bounded reader consumes only in-memory data. Material and library references are inert. Check all three return values if exact source shapes are required. Missing variants use original deterministic Voronoi geometry from `BlockDebrisMesh.h`. The helper does not export, install or redistribute assets.

| Variant | Pieces | Private triangles | Private cut triangles | Generated triangles |
| --- | ---: | ---: | ---: | ---: |
| 1 | 8 | 272 | 156 | 168 |
| 2 | 7 | 194 | 105 | 132 |
| 3 | 7 | 238 | 131 | 152 |

The test executable accepts three optional OBJ paths. Strict MSVC C++20 /O2 /W4 /WX /fp:strict tests passed against both sets of supplied realistic meshes using temporary files and all three generated variants. Checks covered mirrored transformed boxes, rotated UVs, texture IDs, surface tint, volume thresholds, sibling velocities, independent expiry, alpha and scale.

The exposed mass is signed mesh volume times density. The portable solver rescales a posed box proxy to this volume. Java uses cooked convex shapes, so inertia, contact geometry and mass for nonconvex pieces can differ. The tiny blocky proxy uses the equivalent octahedron volume and the visual center. Expired bodies stop drawing but remain in the solver until the model retires. Fragment-to-fragment contacts and pixel-exact UVs remain unverified.

## Client settings and checks

In `mods/fABsPhysicsPro/config/mobs.json`, set `ragdolls` to true. Choose `mobPhysicsType` 1 for blocky or 2 for fractured. Omitting the mode retains the earlier `breakable` switch. New fields default in memory without rewriting existing v1 files.

For local shape comparison, run `python tools/export_mob_patterns.py <v190b.jar> <config-directory>/mob-fractures` with a new destination. The exporter verifies each pattern before writing. No Java assets are packaged.

Dev.76 showed 17 separate textured cuboids for a cow and husk on stairs. Dev.77 removed large-model draw failures by validating batches of up to 4,096 sprites before submission. The experimental `mobTriangleShader` setting can leak pink markers on the adapted Bliss 3LR shader. It defaults to false. The portable path approximates triangular faces with narrow rectangles, which can extend slightly beyond the original mesh. Dev.80 rendered 100 pieces from 17 source cubes on a cow and husk with all three local patterns loaded. The session recorded 433 fracture draws with zero failed submissions.
