# Classic ocean reference for ID 01

This is a portable mathematical comparison against the supplied Fabric and Forge Physics Mod Pro v190b 3.2.8 JARs for 26.4. No checklist item is signed off. Neither the native renderer nor a shader pack was run in this test.

## Integration

Use [OceanClassic.h](../src/OceanClassic.h) with the existing [Wave API v1](../include/WaveApi.h) state. No DLL interface changed. Initialize a world clock once and feed the same state and anchor to the renderer and the boat contact solver. Advancing a clock only while a boat is present would cause the world surface and boat to drift apart. Advance once per simulation interval. Fractional render sampling can use a temporary state copied from the current step.

```cpp
namespace ocean = physics_pro::classic;
auto state = ocean::initialState;
ocean::Settings settings;
// On update, with the interpolated level rain and thunder strengths in [0,1]
if (!ocean::advance(state, seconds, rain, thunder, settings)) return;
// On a uniform source-water vertex, with filtered clearance from both sweeps
auto weight = ocean::vertexWeight(filteredClearance);
auto height = ocean::vertexHeight(state, worldX, worldZ, anchorX, anchorZ, weight);
auto worldY = topWaterBlockY + double(ocean::stillVertexY) + height;
// For pixel shading, use the interpolated waviness and the same XZ
auto surface = ocean::sample(state, worldX, worldZ, anchorX, anchorZ,
                             weight, 1.f, 0.f, settings.oceanDetail);
```

The vertex path changes only Y. The horizontal force is feedback into later phase coordinates. It changes the shape and apparent travel of crests, and feeds the foam texture coordinates. The classic renderer leaves X and Z fixed. The four-cascade FFT displacement in the separate shader include belongs to ID 10.

## Evidence and units

* OceanLayer.generateMesh emits a local mesh translated by the mesh origin. OceanRenderer combines the world anchor with the negated origin for the shader offset. Subtract the common anchor from the world coordinate before conversion to float. OceanWorld.addChunkColumn resets both anchor components when a loaded column origin is more than 36,000 blocks away on either axis. Its uninitialized sentinel is INT32_MAX.
* OceanProcessor.getHeight and calculateAverageHeight use water fractions in ninths and weight heights of 0.8 or above by ten. OceanLayer subtracts 0.001 blocks from the corner result. The uniform source-water base is 8/9 minus 0.001 above the water block's integer Y. The helper cornerY handles the two adjacent sides and diagonal. Negative inputs stand for solid neighbors.
* OceanLayer.calculateVertexWaviness uses the larger of the two swept obstruction values plus one, normalized by range and subtracted from one. At the default 32-block range, a deep uncovered source corner gets 30/32. The CPU contact texture stores 239/255 for the same idealized column. Flowing corners have weight −1. The reference suppresses ripple displacement for negative weights. Zero weight still permits ripples. The renderer must obtain or compute the swept data. This helper does not inspect chunks.
* OceanWorld.update starts the speed and height factors at one. Weather equals max(0, clear setting + rain × rain setting + thunder × thunder setting). Default coefficients are 0, 0.75 and 0.25. Speed approaches 0.9 + 0.2 × weather. Height approaches 0.7 + 0.4 × weather. Each step blends by 1 − exp(−4 × clamp(seconds, 0, 0.25)). The full elapsed interval then advances ocean time by the smoothed speed and configured base speed. Global foam time advances with elapsed seconds independently. The classic branch does not read wind direction. That initialization is gated by the FFT renderer.
* OceanWorld.createRenderUniform passes ocean time rounded to float, independent global time, the detail count, amplitude, horizontal scale, ripple range and foam settings. OceanSettingsScreen ranges are detail 0 to 1, each weather coefficient and base speed 0 to 3, wave height 0 to 2 and horizontal scale 0.1 to 2. Shader amplitude is 13 × configured height × smoothed weather height. This is a scale parameter, not a target crest height.
* The classic core vertex shader uses 13 bands. Each starts from anchor-relative coordinates scaled by 0.035 and configured horizontal scale. Angles advance by 12 radians. Frequency starts at 6 and grows by 1.18, speed starts at 2 and grows by 1.07, weight decays by 0.8, and the phase time factor is 0.45. The first band moves toward negative Z. Its wavelength at unit scale is about 29.92 blocks, with speed about 4.286 blocks per ocean second. Higher bands travel in other directions. Height uses the normalized exponential sine sum centered at 0.5.
* The fragment shader uses 13 + trunc(35 × oceanDetail) bands, default 48. Its normal accumulates weighted slope divided by band weight to the power 0.75, then divides by the total weight to the power 0.25. Its vertical normalization component is 0.6. The Java CPU contact function instead uses 15 bands with a different detail weighting and an additional squared-length division. Keep v1 CPU contact normals for gameplay. Use surface.nx, ny, nz for visual shading. The pixel height is for shading only.
* The modern classic shader-pack path also exposes an ocean-only normal. The helper supplies oceanNx, oceanNy, oceanNz for this purpose. The core program and the classic shader-pack API both preserve vertex X and Z. A positive distant ocean range from Iris uses a smooth fade between 50% and 90% of that distance based on horizontal camera distance. With no such range the blend stays at one. The older Iris include lacks this distance fade. Native shader-pack and stock graphics behavior still need separate observation.
* Ripple input is the edge-masked red channel of the ripple texture. Multiply the sampled red channel by rippleMask(u,v) for each tap. The center adds 0.01 times the value to the vertex height before distance attenuation. Supplying RippleTaps adjusts the normal using four neighbors and the center. Pixel coordinates phaseX and phaseZ and the crest weight are provided for future foam sampling. No ripple texture solver, Java foam textures, or shader source are bundled.

## Reproduction

Run from the project directory in a Visual Studio x64 PowerShell 7 development shell with Node available. Supply the original JAR directory and a JDK 27 javap executable.

```powershell
./tools/ocean-check.ps1 $JarDirectory $Javap
./build/ocean-id01/export.exe point 6 -8 0 0 12 0 0 0.9375
```

The point command takes X, Z, anchor X, anchor Z, elapsed seconds, rain, thunder and vertex weight. It starts from the initial world state, advances in 50 ms steps and applies any remainder. No arguments produce the complete test CSV. The script verifies both JAR digests, compares nine class entries and six shader entries byte for byte and inspects seven OceanWorld methods through javap. The OceanWorld files differ elsewhere, including the loader-specific splash path. Only hashes, coefficients and numerical samples are needed by the portable comparison. The JARs stay outside the project.

## Observed portable results

The MSVC build used C++20 and strict floating point. [Native tests](../tests/ocean-classic.cpp) matched all 480 default clock steps with v1 and compared 8,160 contact and vertex heights at equal mask inputs. Maximum absolute deviation was 0.00001303 blocks. The [independent JS calculation](../tests/ocean-compare.cjs) read coefficients from the JAR and checked 10,548 CSV rows at three detail levels with scale, strength, signed mask, ripple, fade and large-coordinate cases. Maximum vertex and pixel height differences were each 0.000000954 blocks. Maximum normal-vector difference was 0.00000833 and RMS was 0.000000140.

At twelve elapsed seconds, using a 17 × 17 grid from −8 to 8 in each axis and a fixed zero anchor with default deep-water weight, the sampled field was as follows.

| State | Ocean time | Minimum Y offset | Maximum Y offset | Highest grid point X, Z |
| --- | ---: | ---: | ---: | --- |
| Clear | 10.822584 | −2.501348 | 1.520751 | 6, −8 |
| Rain | 12.588706 | −2.903810 | 3.307503 | −2, 7 |
| Thunder with rain | 13.177415 | −2.849939 | 4.467356 | 0, 7 |

These extrema are synthetic samples at one instant. They do not establish a global minimum or maximum, visual parity, GPU rounding agreement or frame time. Future tests should compare identical anchors, weights, settings and timing on the actual visible Bedrock vertex path and each shader path, checking both calm and storm conditions.
