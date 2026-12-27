# Experimental Arke ripple transport

This is an experimental graphics path for the original supplied Bliss 3LR on Arke 0.1.9. The [Arke project](https://github.com/LiteLDev/Arke) documents pack macros but does not provide an event-upload API here. The pack declares [custom images](https://shaders.properties/current/reference/buffers/custom_images/) and [ordered compute programs](https://shaders.properties/current/reference/shadersproperties/ordering/). The first live results below apply only to this pack.

## Probe before simulation

Use tools/export_ripples.py with the original 3LR ZIP and a fresh local output ZIP. Supply the same --origin X Z, --detail and optional --foam-jar as the base exporter. It preserves the depth tag, hull and clock. Install shaders/ripple_signal.json as a local RP particle definition only for a bridge-enabled test. The client integration must check whether the marker exists and whether the intended shader is active. Do not emit it for other packs. No hooks or assets are installed by the exporter.

For each newly published Surface API sequence, take one snapshot. Call ripple::marker(p,frame.sequence,index) once per valid event. Set variables variable.fpp_ru, variable.fpp_rv, variable.fpp_rr, variable.fpp_rg, variable.fpp_rb, variable.fpp_ra from u, v, r, g, b, a respectively, then emit fabsphysicspro:ripple_signal at (p.x,p.y,p.z). Gate the original water column and selected layer on the CPU. The provisional transport accepts only the three existing negative-strength profiles, in-range radius and zero reserved fields. Missing or rejected events do not generate substitute waves.

Unlit marker vertices carry a 2,048-unit UV grid and RGBA8 tags. Sequence parity selects one of two 512-slot banks. A marker stores its world location through the regular camera transform, nearest 1/64 radius, 1/255 strength, mode, serial and frame number. Only the low/low corner writes, using the corrected <0.5 cutoff for each component. All marker vertices clip themselves. Use v3 or later exports, as the v2 predicate allowed four competing writes. A 512 × 16 dark strip at the screen edge shows recent slots, orange for radial, blue for rain and green for boats. If no colors arrive, check particle culling, render path, texture remapping, tint packing and vertex-stage image writes. Each slot occupies one pixel column.

## GPU pilot

Add --simulation --size 512 --layer 62 for a reduced-grid check of the Y=62 water block. Supported sizes are 256, 512, 1024 and 2048. Java's full 2,048² grid covers 64 blocks. Buffer requirements are roughly 48 MiB at that size for two RG16F histories and a signed R32I impulse field. Costs and propagation change at lower resolutions.

Seven Overworld deferred compute programs consume the inbox, reject duplicate serials, deposit signed overlapping impulses with 16 fractional bits, schedule up to five 60 Hz steps and advect and propagate the two histories. Separate programs avoid a workgroup-local barrier being mistaken for an image-wide barrier. Water vertex height and fragment normal use Classic's edge fade and slope response. See RIPPLE.md for the CPU oracle. This path targets one layer. The provisional serial deduplication window is 120 frames. Rapid sequence wrap, missing marker draws, paused clocks, camera precision and half-float rounding can affect results. The shader depends on Arke honoring compute dispatch, custom image format and clear flags, ordered visibility and normalized texture lookup. Test the receipt strip under motion and reprojection before assessing waves.

## Offline checks

tests/ripple-bridge.cpp passed MSVC /W4 /WX /fp:strict for 12,288 event packets, signed payloads, two UV quantizers, bank and serial wrapping and invalid data. tests/test_ripple_bridge.py validates the actual receiver corner thresholds, marker contract, generated entries, include insertion, one-layer sizing, Hull, Classic and foam preservation, duplicate rejection and source protection. These checks do not compile GLSL, verify GPU synchronization or confirm live visuals.


## Live checks

In dev.30 the single-layer 512² diagnostic at Y 62 recorded scattered rain impulses and a boat trace that changed direction on reversal. The earlier player drop produced an expanding, fading ring. A 2048² export ran in Arke with the diagnostic removed. Wake distortion was subtle in daylight. Other water levels, explosions, offscreen events and independent Java timing comparisons remain open. To include the marker in a local pack use `tools/export_effects.py --signals`. Reopen the client after selecting a different ocean mode to synchronize the simulation clock.
