# ID 33 · Articulated death rig

## Scope

[RagdollRig.h](../src/RagdollRig.h) builds a portable set of parent and child constraints from **already posed** cuboids. No mesh, texture, game pointer or animation file is persisted. The model loader is independent of the game and runs no solver. No client hook, stock death suppression, rendering or gameplay setting is added here.

The supplied Fabric and Forge v190b disassemblies matched for Ragdoll, RagdollJoint, RagdollMapper, BreakableRagdoll and VanillaRagdollHook after normalizing constant-pool references. The Java mod computes a rig dynamically. It does not supply a single neutral-pose JSON skeleton for these entities.

## Loading captures

Use `physics_pro::ragdoll`. Each `Part` stores the pivot, mesh offset and transform scale. Supply all three in a consistent coordinate frame local to the death pose. Keep a large world translation outside this calculation. The Java code divides model vertex coordinates by 16 and applies the posed transform before computing mesh offsets. Do not divide again when supplying already transformed block units.

1. For each visible cuboid, call `capture(pivot, vertices, scale)` with the pose translation at its pivot, the transformed face vertices in draw order, and the three positive axis lengths of the transform. Repeated face vertices matter. The offset is the float arithmetic mean, not a bounding-box midpoint. Supply only cuboids with usable volume.
2. Pass a span of `Bone{canonicalName, part, cubeIndex}` to `loadNamed(layout, bones, settings)`. The first cube in a part has index 0. Additional contiguous cuboids are fixed to that first cube. Supply only visible overlays. Resolve Bedrock names explicitly before loading. The loader does not infer families from entity IDs.
3. For an independently mapped model, pass the captured parts and a span of `Connection{first, second, fixed, onlyVisual, stopCollision}` to `load`. The first endpoint supplies the pivot. The second endpoint of the first edge in a component becomes its root. Depth-first traversal follows Java connection order and reverses the two anchors when the first endpoint is the child. Remaining isolated parts become separate roots.
4. Keep the source parts and mesh data in the caller. Output indices reference this input order. Create dynamic objects for `rig.bodies` only. Merge each `rig.attachments` into its parent using the supplied shift in the common posed frame. A fixed attachment has no movable joint. A visual-only attachment contributes no collider. Java can also transform unequal local frames before merging, so the caller must already have transformed geometry into the shared frame.
5. For each `rig.joints` entry, use the two local anchor translations, identity local joint rotations and the common `rig.limits`. The Java D6 configuration limits twist to ±π/2, both swing cone angles to π/2 and uses limit spring stiffness and damping 1. Translation stays locked. Setting stopCollision changes the child’s Java physics group to 2 and mask to 21. A future collision solver must interpret those groups.

| Layout | Required names or indices |
| --- | --- |
| Humanoid | head, body, right_arm, left_arm, right_leg, left_leg |
| Player | Same six. Optional visible left_pants, right_pants, left_sleeve, right_sleeve, jacket and hat are fixed visual attachments. |
| Quadruped and Creeper | head, body, right_front_leg, left_front_leg, right_hind_leg, left_hind_leg |
| `loadJavaSpider` | Exactly 11 cuboids in the filtered Java order. Root 4 connects to 0 and 5, then 1, 2, 3 and 6 through 10 with stopCollision enabled on those last eight. |

The quadruped layout is the ordinary six-part branch. Special species, baby variants, held items, extra armor layers and mods supplying their own Java model hooks need separate mapping. An unmatched, cyclic or ambiguous graph, nested fixed attachments, invalid transforms and unknown named parts fail closed. The 256-part bound limits traversal and storage per captured model. It is independent of the global ragdoll limit.

## Numerical checks

For a connection A → B, the first local anchor is the componentwise product of (pivot A − offset A) and scale B. The second uses (pivot A − offset B) and scale A. This opposite-scale pairing occurs in Ragdoll.addConnection in both loaders. The pivot and mesh offsets are floats. Subtractions are single precision, scale multiplication is double precision, then the coordinates narrow to floats when BreakableRagdoll constructs the joint transforms.

The global mob defaults in ConfigClient and the supplied Fabric profile are ordinary Ragdoll (ordinal 0), 4 seconds lifetime, 3 seconds variance, jointBreakForce 1, jointBlood 1 and a 16-ragdoll limit. `sampleLifetime` uses the float lifetime plus a float random fraction times float variance, floored by the animation despawn duration. BreakableRagdoll shares the first live root’s sampled time across the entire rig. The caller enforces the world limit. Modes 6 and 7 set an equal break force and torque only when the configured value is positive. Mode 0 never sets them. Separation and blood emission belong to later simulation work.

`launch` describes the Java velocity override when the supplied velocity’s squared length exceeds 0.01. Linear components narrow to float. Angular components use three independent random float fractions minus 0.5, times 10. Absence means leave the initial velocity unchanged.

[The standalone C++ test](../tests/ragdoll-rig.cpp) passed MSVC C++20 /W4 /WX /O2 /fp:strict. A separate temporary Java fixture ran only the profile’s JOML 1.10.9 library, using 257 generated pairs with 24 face vertices per mesh, nonuniform scales and distinct pivots. The rolling checksum of both offsets and both ordered anchors as raw float words matched 0xd878a758. Neutral head, torso and right shoulder checks use the matching Java 26.4 HumanoidModel.createMesh measurements. Other checks cover reordered sources, visible overlays, repeated cuboids, reversed edges, disconnected roots, invalid input, collision flags, break settings, lifetime and velocity. Neither mod JAR was executed.

## Pinned Bedrock SDK handoff

The inspected client 26.60.14 headers expose `DataDrivenRenderer::$render(BaseActorRenderContext&, ActorRenderData&)`. The render data includes mActor, mIsInUI and mAnimationComponent. The AnimationComponent field mBoneOrientations stores vectors by SkeletalHierarchyIndex. BoneOrientation exposes mName, mMatrix, mPivot and mParentBoneIndex. DataDrivenGeometry exposes mModelParts and mSkeletalHierarchyIndex. ModelPart exposes mName, mBoneOrientationIndex, mCubes, mVisible and mNeverRender. Cube exposes mOrigin, mSize, mRotation, mCubePivot and mPolygons. The per-part render method and geometry copy method are marked MCNAPI. Treat them as unavailable direct entry points.

These declarations alone do not establish safe access to a complete animated mesh during a death. Before wiring, confirm the geometry and hierarchy indices refer to the same render submission, the matrix and pivot spaces, the active visible layers, and the actual death transition. LeviLamina declares MobDieEvent and PlayerDieEvent. Check whether each reaches a remote client and deduplicate a player event by runtime ID, level and dimension. Never retain native pointers across callbacks. Ground contact, slope and stair collisions, force separation, camera-relative transforms and rendered pose continuity are still unverified.
