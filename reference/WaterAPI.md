# Advanced water API v1

A shader author can opt into the offline Arke water exporter without registering a file hash. Each version still needs a local export and an in-game check. This interface covers Overworld wave displacement, world-space normals and optional foam. Distant terrain, rain impact events and boat masking require additional integration.

Use GLSL 330–460 compatibility profiles. In both `shaders/world0/gbuffers_water.vsh` and `.fsh`, declare the following before conditionals and before `main`. Declare the camera only once.

```glsl
uniform vec3 cameraPosition;
#define FPP_WATER_API 1
#include "/lib/fpp_water_v1.glsl"
```

Supply a fallback file at `shaders/lib/fpp_water_v1.glsl`. For example, these functions leave the original surface unchanged.

```glsl
vec3 fppWaterOffset(vec3 point, bool water, float alpha) { return vec3(0.0); }
vec4 fppWaterSurface(vec3 normal) { return vec4(normal, 0.0); }
```

Call `fppWaterOffset(worldPosition, isWater, gl_Color.a)` in the vertex entry point for every vertex. Pass absolute block coordinates before animation and the original vertex alpha. Add the returned world-space offset before projecting into view space. Do not displace the surface twice.

In the fragment entry point call `fppWaterSurface(worldNormal)` on the top water surface. Its xyz components are a world-space normal. The w component is the foam coverage, zero without a foam texture. Apply the normal to your lighting and reflection calculations and blend the lit foam colour by coverage.

Reserve deferred passes 4 through 7, colortex22, the fppFft and fppFoam resources and the generated include `/lib/fpp_advanced_v1.glsl`. The current implementation requires a vertex and fragment program without a geometry stage. The pack must include shaders.properties and support custom images. Do not mix these entry points with Java ocean calls.

Run [the library exporter](../README.md#enable-advanced-water) from the same source revision as the client. Inspect its per-pack results. If a pack is incompatible it should keep its own water. The original ZIP remains unchanged. Passing the structural checks does not prove that every shader option compiles or renders correctly.
