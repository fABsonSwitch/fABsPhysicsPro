# Java module inventory

Counts include nested classes and bundled utilities under the mod namespace. See [individual classes](CLASSES.tsv) for loader differences. A mixin registration records its declared side. Compatibility conditions can prevent it from loading.

| Loader | Classes | Common mixins | Client mixins | Server mixins |
|---|---:|---:|---:|---:|
| fabric | 1379 | 0 | 171 | 2 |
| forge | 1150 | 0 | 171 | 2 |

| Package | Fabric | Forge |
|---|---:|---:|
| antlr/v4/runtime | 59 | 0 |
| antlr/v4/runtime/atn | 87 | 0 |
| antlr/v4/runtime/dfa | 6 | 0 |
| antlr/v4/runtime/misc | 27 | 0 |
| antlr/v4/runtime/tree | 15 | 0 |
| antlr/v4/runtime/tree/pattern | 10 | 0 |
| antlr/v4/runtime/tree/xpath | 11 | 0 |
| bridge | 12 | 13 |
| compat | 17 | 16 |
| config | 10 | 10 |
| glsl | 13 | 0 |
| glsl/antlr | 1 | 0 |
| jbox2d/callbacks | 13 | 13 |
| jbox2d/collision | 35 | 35 |
| jbox2d/collision/broadphase | 6 | 6 |
| jbox2d/collision/shapes | 7 | 7 |
| jbox2d/common | 17 | 17 |
| jbox2d/dynamics | 17 | 17 |
| jbox2d/dynamics/contacts | 20 | 20 |
| jbox2d/dynamics/joints | 31 | 31 |
| jbox2d/particle | 27 | 27 |
| jbox2d/pooling | 3 | 3 |
| jbox2d/pooling/arrays | 4 | 4 |
| jbox2d/pooling/normal | 17 | 17 |
| jbox2d/pooling/stacks | 1 | 1 |
| math | 22 | 22 |
| minecraft | 11 | 11 |
| minecraft/weather | 16 | 16 |
| mixins | 49 | 50 |
| mixins/betterblockentities | 1 | 1 |
| mixins/cloth | 19 | 19 |
| mixins/emf | 2 | 2 |
| mixins/fabricapi | 3 | 3 |
| mixins/flashback | 2 | 2 |
| mixins/forge | 0 | 1 |
| mixins/guiphysics | 4 | 4 |
| mixins/immediatelyfast | 1 | 1 |
| mixins/iris | 17 | 17 |
| mixins/item | 7 | 7 |
| mixins/liquid | 1 | 1 |
| mixins/moreculling | 1 | 1 |
| mixins/ocean | 16 | 16 |
| mixins/optifine | 4 | 4 |
| mixins/particle | 2 | 2 |
| mixins/settings | 2 | 2 |
| mixins/smoke | 6 | 6 |
| mixins/snow | 6 | 6 |
| mixins/sodium | 5 | 5 |
| mixins/vines | 14 | 13 |
| mixins/vivecraft | 3 | 3 |
| mixins/voxy | 1 | 1 |
| mixins/weather | 6 | 6 |
| model | 5 | 5 |
| opengl | 12 | 12 |
| physics | 42 | 41 |
| physics/animation | 4 | 4 |
| physics/liquid | 8 | 8 |
| physics/liquid/compute | 35 | 35 |
| physics/ocean | 54 | 54 |
| physics/ocean/storage | 12 | 12 |
| physics/ocean/test | 6 | 6 |
| physics/ocean/thread | 1 | 1 |
| physics/ragdoll | 18 | 18 |
| physics/render | 7 | 7 |
| physics/settings | 24 | 24 |
| physics/settings/animation | 18 | 18 |
| physics/settings/blocks | 7 | 7 |
| physics/settings/cloth | 13 | 13 |
| physics/settings/gui | 28 | 28 |
| physics/settings/gui/legacy | 24 | 24 |
| physics/settings/mobs | 10 | 10 |
| physics/settings/snow | 5 | 5 |
| physics/settings/ux | 24 | 24 |
| physics/settings/vines | 8 | 8 |
| physics/smoke | 27 | 27 |
| physics/smoke/fire | 18 | 18 |
| physics/smoke/pixelated | 4 | 4 |
| physics/smoke/volumetric | 11 | 11 |
| physics/snow | 21 | 21 |
| physics/snow/contouring | 5 | 5 |
| physics/snow/math | 9 | 9 |
| physics/snow/storage | 4 | 4 |
| physics/snow/thread | 7 | 7 |
| physics/sound | 2 | 2 |
| physics/verlet | 20 | 20 |
| physics/verlet/constraints | 12 | 12 |
| physics/verlet/test | 6 | 6 |
| physics/vines | 19 | 19 |
| physics/wind | 9 | 9 |
| render | 42 | 42 |
| render/fft | 27 | 27 |
| render/shader | 9 | 9 |
| render/texture | 1 | 1 |
| render/util | 20 | 20 |
| util | 17 | 17 |
| util/cpp | 37 | 37 |
