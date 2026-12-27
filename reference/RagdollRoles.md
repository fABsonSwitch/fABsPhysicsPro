# ID 33 · Bedrock part names

[RagdollRoles.h](../src/RagdollRoles.h) maps captured part names to the [portable mesh](RagdollMesh.md) and [rig](RagdollRig.md). It never infers a body plan from the number of parts alone.

## Call site

Pass one `mesh::Source` per captured segment in capture order. The raw role is the original Bedrock bone name. Keep the face arrays alive through binding.

```cpp
auto binding = roles::map(typeName, sources);
if (!binding || !binding->bind(model, settings)) return false;
auto seeds = model.seeds(pose.position);
if (!simulation.initialize(model.rig(), seeds)) return false;
```

On failure keep the stock death path. The caller must exclude a stale model from submission on that failure. `binding->sources` retains the source order, pivots, face spans, scales and box sizes. Only names change. A successfully bound model owns its geometry. Shader textures and material IDs stay with the caller.

The automatic selector accepts the bare vanilla ID or the same ID under `minecraft:`. Supported candidates are husk, zombie, skeleton, wither skeleton, stray, enderman, player, pig, cow, mooshroom, sheep, creeper, spider and cave spider. Complete matching geometry is required even for these IDs. A caller with independent model provenance can explicitly pass `roles::Family` instead of the ID. Unknown namespaces, unsupported IDs, unrecognized visible segments, missing limbs, duplicate canonical roles or noncontiguous cube indices cause fallback. Named overlays must already be visibility-filtered. Repeated armor layers, held items and special baby variants have no automatic treatment.

## Evidence

The supplied Fabric and Forge v190b archives for 26.4 have byte-identical `VanillaRagdollHook` and `RagdollMapper` classes. Humanoid, ordinary quadruped and creeper branches use named head and limb links to the body. The player branch attaches visible pants, sleeves, jacket and hat to their base parts. The skeleton branch includes a fixed visual hat. Names are compared using ASCII case folding and ignoring underscores. A torso alias maps to body. Additional explicit cube indices on base parts follow the fixed attachment rules in the existing rig loader.

| dev.69 capture | Segment order | Faces | Existing live rig message | Portable fixture |
| --- | --- | ---: | --- | --- |
| Husk | body, head, leftarm, leftleg, rightarm, rightleg | 36 | 6 bodies, 72 triangles | 6 bodies, 72 triangles |
| Pig | body, head, leg0–3 | 48 | 6 bodies, 96 triangles | 6 bodies, 96 triangles |
| Creeper | body, head, leg0–3 | 36 | 6 bodies, 72 triangles | 6 bodies, 72 triangles |
| Cow | body, head, leg0–3 | 66 | 6 bodies, 132 triangles | 6 bodies, 132 triangles |
| Spider | body0, body1, head, leg0–7 | 66 | Geometry only | 11 bodies, 132 triangles |

The pig and cow pivots in the local report place leg0/1 at the rear and leg2/3 at the front. The even-numbered legs lie on the right in the captured coordinate system, using forward crossed with up. The creeper follows the same paired layout. For the spider, the four consecutive pairs progress from hind through middle hind and middle front to front. Tests check the spider pivot projections directly.

## Spider reconstruction

The Java hook trims the filtered spider list to eleven and links indices 0 and 5 to 4. The other eight children also link to 4 with `stopCollision` set. The matching 26.4 Minecraft `SpiderModel` defines head, body0, body1 and eight named legs. The ordinary child map in `PartDefinition` is a Java HashMap baked in entry order into an array map. Reconstructing the eleven distinct buckets for those names gives the following traversal for this version.

| Index | Part | Index | Part |
| ---: | --- | ---: | --- |
| 0 | head | 6 | left_hind_leg |
| 1 | right_front_leg | 7 | right_middle_hind_leg |
| 2 | right_hind_leg | 8 | right_middle_front_leg |
| 3 | left_middle_front_leg | 9 | left_middle_hind_leg |
| 4 | body0 | 10 | left_front_leg |
| 5 | body1 | | |

The bridge resolves each endpoint by name before creating the edges. Applying the raw Java indices directly to the dev.69 Bedrock order would make leg1 the root. The portable solver records the collision flags but currently has no limb-to-limb contacts.

## Checks

[Standalone role tests](../tests/ragdoll-roles.cpp) passed MSVC C++20 /W4 /WX /fp:strict /O2 with synthetic vertices, the report's names and face counts, a reversed spider order, per-source texture checks, explicit player overlays and malformed input. Live report messages demonstrate capture and initial binding only. Final textures, motion, spider behavior in game and families absent from that report remain unverified.
