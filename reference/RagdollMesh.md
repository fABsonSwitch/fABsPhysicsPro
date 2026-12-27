# IDs 33–34 · Posed triangles

[RagdollMesh.h](../src/RagdollMesh.h) connects [posed rig capture](RagdollRig.md) to [Dynamics](RagdollDynamics.md). The client owns the source of the geometry, the lookup table for material and texture indices, and rendering.

## Capture once

In `physics_pro::ragdoll::mesh`, supply one `Source` for each captured cuboid, in original source order. All pivots and vertices share a common posed frame relative to an actor origin. Coordinates are in blocks. Keep the world translation separate so that float mesh averaging remains accurate far from spawn.

- `Vertex{position, normal, u, v}` retains the two texture coordinates exactly. Supply normals already transformed into the posed frame, or a zero vector for a triangle normal from the winding. Supplied normals are normalized. The renderer chooses the coordinate convention, culling and UV range.
- `Face{vertices, count, material, texture}` holds four corner slots. Use count 3 for a triangle or 4 for a convex quad. The unused slot is ignored. Material and texture are caller-defined 32-bit indices. Quads split along the 0–2 diagonal into 012 and 023. Reversed winding stays reversed. Separate faces can reuse positions with different UVs.
- `Source{role, pivot, faces, cube, scale, boxSize}` uses the canonical role and cube number from the rig. Scale is transform metadata for anchor construction. Posed vertices and pivots already include the scale. For axis scaling before posing, `scaled(vertex, factors)` applies positive component scale about the capture origin and inverse-transpose normal scaling. Apply the same scale to the pivot. Do not repeat this step on posed inputs.
- `boxSize` specifies full collision lengths. Zero selects the posed bounds of usable corners. Thin or planar dynamic geometry requires explicit extents in the solver range 0.001 to 64 per axis. Fixed overlays may be planar. A rotated pose's axis-aligned bounds can overestimate collision volume.

```cpp
namespace rg = physics_pro::ragdoll;
rg::mesh::Mesh model;
rg::Dynamics dynamics;
if (!model.bind(rg::Layout::Player, sources, settings)) return false;
auto seeds = model.seeds(worldOrigin);
// Fill per-body linear and angular velocities here.
if (!dynamics.initialize(model.rig(), seeds)) return false;
```

For custom links use `model.bind(edges, sources, settings)` with a span of `Connection`. Keep each model paired with its own state. A failed bind preserves the previous mesh. A successful bind copies geometry, role strings and indices. Caller-owned face spans may then expire. The mesh owns no GPU handles.

## Draw

Advance the simulation as described in the dynamics notes, then consume the interpolated triangles synchronously.

```cpp
bool ok = model.draw(dynamics, alpha, [&](rg::mesh::Triangle const& t) {
    submit(t.source, t.material, t.texture, t.vertices);
});
```

Each temporary triangle contains three world-space vertices. Subtract the view origin in double precision before narrowing for a camera-relative renderer. Positions include translation and rotation. Normals receive rotation only. Fixed overlays follow the same parent after joint failure. Use `role(source)` and `cube(source)` for the original model mapping. The callback must copy any queued output and keep the matching textures available. Draw allocates no geometry and checks the source count, but cannot identify another simulation with the same number of parts.

## Bounds and verification

The bridge accepts at most 256 sources and 4,096 input faces per model. Each role has a 128-byte cap. Nonfinite data, unsupported counts and a part with no usable triangles fail binding. Triangles with squared cross-product magnitude at most 1e-24 are discarded. Usable input corners count once per face for the Java-style mean, including repeated corners across faces. This avoids overcounting the shared quad diagonal. Fixed attachment offsets are rebased once to compensate for the rig's float shift rounding.

[Standalone tests](../tests/ragdoll-mesh.cpp) passed with MSVC C++20 /O2 /W4 /WX /fp:strict. They exercise an eight-source player with hat and second head cube, a large world origin, discarded input data, UV and material preservation, reversed winding, nonuniform scale, a detached rotating limb with a fixed overlay, interpolation, malformed faces and failed rebinding. The bridge has no live capture, texture acquisition, submission, graphics backend or gameplay verification.
