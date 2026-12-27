# Optional native debris rendering

The client observer, solver and rendering entry points are separate. [BlockDebris.md](BlockDebris.md) covers simulation and previous-block capture. [BlockDebrisRender.h](../src/client/BlockDebrisRender.h) declares the renderer. This is an experimental client feature. The client enables it when a valid `block-debris.json` is present in the mod configuration directory.

- Enable `debris::enableRender(debris::RenderMode::Observe)` for availability checks or `RenderMode::Atlas` for drawing. The level renderer hook calls the original first. Only the opaque block-entity pass of an on-screen, non-map view matching the published level and with an identity world transform is eligible. No original geometry, particles, matrices or materials are removed or altered.
- After each client simulation tick call `debris::publishRender(player, client.world.bodies())`. A snapshot contains value copies and shared immutable shapes. It does not retain the span, native blocks, renderers, the player or the level. A level address is compared only as an identity token. Prior frames provide stable ID interpolation between client ticks. Call `clearRender()` when leaving a level. Check `disableRender()` before unload. If it reports a pending pass, wait for that pass to return and retry on the owning thread.
- Vanilla block registry name and data resolve graphics, texture variant and mapped faces on the client tick. UV projections respect face rotation or mirroring and local visual bounds. Particle mode keeps its quarter-size crop. Skin tint comes from the block's data color, with brightness sampled from the current loaded cell. The modern pass uses alpha testing for both opaque and cutout faces, with a separate batch for fades. Unsupported layers and missing textures are skipped. Surface quads on arbitrary multipart models, biome tint, transparent blocks, block entities, UV animation and per-pixel lighting are not reproduced by this adapter.
- [BlockDebrisDraw.h](../src/BlockDebrisDraw.h) produces camera-relative triangle positions, normals, UV and color. [BlockDebrisRender.cpp](../src/client/BlockDebrisRender.cpp) uses an independent Tessellator with the current buffer resource service. It checks generated channel lengths before passing the current ItemRenderer atlas and particle materials to MeshHelpers. Each frame is bounded to 512 instances, 64 distinct skins and 49,152 vertices. Bodies over the budget are skipped whole. No texture asset is shipped.

## Diagnostics

Inspect `debris::renderStats()` after breaking a stone block. The observer's notification count, simulator's live count and renderer's published count should rise in that order. The following counters are cumulative except `inFlight`.

| Field | Meaning |
| --- | --- |
| calls | Opaque block-entity callbacks after the native operation |
| passes | Published geometry with supported camera and pass |
| published | Usable body snapshots copied from simulation |
| missing | Missing registry, variant, texture or supported layer |
| overflow | Instance, skin or vertex cap reached |
| skipped | Level, screen, map, camera or matrix guard prevented drawing |
| unavailable | Missing material, atlas or buffer service |
| rejected | Geometry or channel validation failed, or a C++ exception was caught |
| submitted, vertices | Native mesh calls and vertices submitted in Atlas mode |
| inFlight | Active callbacks that must leave before unloading |

## Offline checks

[block-debris-draw.cpp](../tests/block-debris-draw.cpp) passed MSVC /O2 /std:c++20 /W4 /WX /fp:strict. The checks cover all six face directions, normalized UV bounds, slab visual height, 21-million-block camera-relative coordinates, prior-frame interpolation, retained shapes after solver clear, malformed data, per-body budget refusal and normals. One fixture emitted 2,304 particle vertices, 3,312 fractured vertices and 8,988 stepped vertices. The full native renderer compiled in an isolated clang-cl object and linked with LeviLamina 26.60.14 and v26.60.5-client.22 import data.

## Client observations

Dev.42 rendered whole, fractured, crumbled and fading particle bodies in the stock client. Textures appeared too dark at noon. With Bliss 3LR under Arke 0.1.9, the original draws were invisible. Dev.45 captures a terrain atlas view in the block pass, then submits after the modern particle renderer using its camera. Of 403 particle passes with live bodies, 401 submitted geometry. No additional debris was visible under Bliss. A vanilla destruction event still produced stock chips. The shader path and daylight lighting remain open. Keep this feature disabled for normal play.

Dev.45p and dev.46 use the particle atlas path. Gold fragments were visible on Bliss 3LR with this path. The renderer still uses box faces for irregular fragments. The earlier stock test predates the material change.
