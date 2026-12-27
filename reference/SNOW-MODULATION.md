# Snow surface variation

The supplied Fabric and Forge Physics Mod Pro v190b archives for Minecraft 26.4 both declare version 3.2.8. The following class files under `net/diebuddies` match byte for byte across loaders.

| Class | SHA-256 |
| --- | --- |
| math/PerlinNoise | e6392ac0d6df0b6055d3419e69ae7d017c9858ecc35eb3b381759db25ff290e1 |
| physics/snow/WorldContouring | db3ece25aabc4b4a17f55b028449f65e567842dd708653093d27beb889f7ebe8 |
| physics/snow/IChunk | 90ec2f32ee720337e1a434c07818fbe89cb5bfb7910c4ea81342ae690ee777fb |
| physics/snow/Index | e26022296ced59f691dcf5f57fe84f12b98a58909a92e360d39524da27056361 |
| physics/snow/storage/StorageSnow | c20c452386ab77d5614b9f7585fa6c432ae8651f38f84405dce646b0eeb874b0 |
| physics/snow/ChunkContouring | fedd1878ddd940f6cb178198c0a987983e442801dfb1bdc39c7e66cf71cd36db |

## Density

`WorldContouring.run` builds the table once. A section is 16 blocks wide with n = 2 or 4 samples per block. The field repeats every 16 blocks on each axis. `Index.chunkStorage` is y-fast, then z, then x. The public Bedrock track array remains x-fast, then z, then y.

- The broad Perlin field uses java.util.Random seed 0, period n and local voxel coordinates divided by 16. Its value is scaled by 0.5 and shifted up by 0.5.
- The fine field uses seed 1, period 8n and coordinates divided by 2.
- Multiply each by 3.5, sum, multiply by 0.5 and 127, truncate toward zero and clamp to [−107,107]. This is the raw signed offset.
- `StorageSnow.getData` leaves a voxel written through `setAndInvalidate` unchanged. An untouched −127 sample becomes max(−126, −127 + offset). Other negative samples pass through. Nonnegative values add the offset with saturation at ±127.
- `IChunk.getDataByte`, `getDataByteFast` and `getData` use this field. The camera interpolates normalized samples x, y, then z. At missing sections Java returns empty density. The port cancels the mesh or ray if its reader reports unloaded data.

`MixinClientChunkManager` creates snow storage even for empty sections in a loaded column. `SnowSearcher` includes active configured blocks and eligible snowy ground. With the supplied profile, layers, full snow, powder and snowy grass, podzol or mycelium contribute solid voxels. The variation also affects the surrounding empty voxels. It changes the zero crossing on every exposed side. Beneath an untracked horizontal sheet a −20 outer sample and +127 inner sample place the bottom about 0.364/n blocks below nominal, before explicit thickness. There is no additional filler block. With two occupied rows across the interface there is no interior face. Stock face availability and lighting remain renderer concerns.

## Portable checks and limits

`SnowModulation(n)` initializes a shared 32 or 256 KiB table. Pass the handle to both the terrain and camera paths. A null handle preserves the old unmodulated behavior. Wrong-resolution handles reject the sample. The first measured table builds took about 4 and 36 ms respectively with optimized MSVC. Construct ahead of the first render.

The independently written `tests/SnowModulationOracle.java` uses JDK Random and an explicit gradient switch. It does not load the Minecraft or mod JARs. Run it with an optional new output filename and give that file to the compiled `tests/snow-modulation.cpp` for full byte comparison. Without a file the C++ test checks both table fingerprints. Every one of the 294,912 raw bytes matched.

| Extent | SHA-256 of signed offset bytes |
| --- | --- |
| 32³ | 36597c95582841c3dc2960078f54fc8af8bca6edbcb46fffebfbce23aec74e98 |
| 64³ | 919cb7704256216404037f4d6aebb9e91606f238f11253cce332d2c1bc015cb4 |

Bedrock v1 carries no per-voxel edit mask. The reader compares each stored sample to the block's initial occupancy. It cannot distinguish a write of −127 into an already empty row from untouched air. Shading, camera clipping, bottom coverage and transition visibility require separate gameplay checks. The block renderer retains full perimeter vertices in all four detail levels. It simplifies untracked regular sheets at zero offset, with full sampling for noisy flat shading, displaced sheets, edges and tracks. Java instead uses a separate cross-section seam octree.
