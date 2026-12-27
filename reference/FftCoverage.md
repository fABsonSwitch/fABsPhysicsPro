# FFT crest coverage comparison

The supplied Fabric v190b JAR for 26.4 registers the ocean foam PNG with `net.diebuddies.render.texture.SingleChannelTexture`. Its 2048 × 2048 grayscale source uses linear R8_UNORM, 12 levels including the base image, and a rounded average of four unsigned bytes at each reduction, `(sum + 2) / 4`. The texture metadata selects repeat addressing and linear filtering. The source red-channel mean is 0.570470. The image is data, so an sRGB decode changes the result considerably.

`FftOceanRenderer.update` advances history once per render generation. It passes the same `OceanWorld.getFftTime()` to simulation and material. The supplied profile uses ocean detail 1, amount 0.8, opacity 0.5 and speed 1. The JAR resets contrast to 2.25 and texture scale to 1. Configured simulation resolution is 256. The renderer samples a repeat-filtered mipmapped 2D array of combined normals and temporal foam. It filters layers 0 and 3 bicubically. The port maps those reads into padded 2D atlases with explicit LOD. A fractional frame must advance both the FFT phase and foam noise. The shared foam shader now uses the same sub-tick contribution as the transform.

## Offscreen method

An isolated WGL check on the RTX 2080 Ti reused the passes and texture setup in [fft-gpu.cpp](../tests/fft-gpu.cpp). It built a 512 × 512 orthographic sample centered on the wave origin, using heading 122°, amplitude numerator 2.5, depth 30/32 and no remote fade or ripples. It seeded empty history, then ran steps from 0 through 3 × update rate inclusive, using FFT seconds `43 + 0.77 × 0.98 × step / rate`. GPU history was shared between the two consumers to isolate sampling and material differences.

For the reference path the test stripped the one-cell atlas gutters, uploaded an RGBA16F 2D array, generated its mips, and evaluated the normal/foam, noise and foam material functions from the local JAR's `assets/physicsmod/shaders/include/ocean_foam.glsl`. The port used [fft_water.glsl](../shaders/fft_water.glsl) and [fft_foam.glsl](../shaders/fft_foam.glsl) with the original padded surface and mip pyramid. Both paths received the same local foam image and time. The readback compared opacity before pack lighting, fog, reflection and post-processing. The 0.02 threshold below is only a reporting convention. No private shader or texture is included here.

## Results

With Java's rounded linear mip chain, 256 cells and 60 simulation updates per second, the share of pixels above 0.02 opacity was very close. MAE is the mean absolute per-pixel opacity error.

| Square width in blocks | Java | Port | MAE |
|---:|---:|---:|---:|
| 10 | 14.801% | 14.801% | 0.00000116 |
| 50 | 3.566% | 3.567% | 0.00000085 |
| 200 | 7.172% | 7.172% | 0.00000189 |
| 600 | 4.869% | 4.863% | 0.00001047 |

Changing only the port's foam sampler at 50 blocks gave 4.445% with linear repeat and no mipmaps, 0.396% with a GPU-generated sRGB mip chain and repeat, and 1.643% with a GPU-generated linear mip chain and clamp-to-edge. These are sensitivity checks. Arke's live texture format, address mode, mip completeness and final blending were not observed here.

Changing the number of history updates or grid size also affects the same 50-block sample. Values use Java's rounded mip chain.

| Grid side | 30 updates/s | 60 updates/s | 144 updates/s |
|---:|---:|---:|---:|
| 64 | 0.216% | 0.632% | 1.534% |
| 128 | 0.691% | 1.666% | 2.098% |
| 256 | 1.579% | 3.567% | 6.226% |

At 256 cells the mean Euclidean normal difference across tested widths was at most 0.001944. The two LOD paths need not match exactly because the JAR uses implicit derivatives of each cubic tap and the port derives one LOD per cascade. The measured differences do not justify removing mip reads, changing contrast or increasing opacity. Before comparing live exports, match origin, time, frame rate, heading, resolution and exposure. Check linear texture storage, repeat and mip filtering, then inspect the pack's final foam blend.
