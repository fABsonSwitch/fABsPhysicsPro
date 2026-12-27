# Patterned banner cloth

The supplied Java v190b Fabric and Forge 26.4 `BannerConstraint.render` methods draw the dyed base followed by the ordered pattern sprites. The Bedrock implementation reads the active banner sheet through `TextureGroup::getCachedImageOrLoadAsync` on the client level tick. It resolves the pattern names through a temporary banner item at the loaded position. The ID sequence and colors must match the block actor snapshot before the design can be used. Renderer callbacks keep no references to the item, registry or pixels.

The standard Bedrock sheet at `textures/entity/banner/banner` has an 8 × 8 tile layout. The reader checks for a 512 × 512 RGBA image, detects row order using asymmetric stripe samples and reads 20 × 40 alpha masks. The supported set comprises 38 named masks, from border to triangles_top. Up to 16 ordered layers are combined with the existing dye palette. The implementation reads no external image files and ships no copied atlas.

The cloth retains its original pins, interpolation, pole constraint, wind, collision, smooth shading option and two-sided rendering. Flat cells containing multiple colors are split at texel boundaries. Sharp folds retain their triangles and use the center sample to avoid opening seams. The resulting solid colors approximate the motif. Fabric grain and shader-specific layer blending are outside this implementation.

Captain banners, unknown motifs, missing textures, inconsistent layer data and incompatible sheets use normal Minecraft rendering. Plain flags retain their original base dye. At most two looks are resolved per level tick. An unavailable design is retried after 20 ticks. A successful design is refreshed after 200 ticks or when the appearance changes.

## Verification

The local 26.60 vanilla TGA passed the layout and coverage checks for all 38 masks. `tests/banner-patterns.cpp` uses synthetic image data to exercise orientation, size rejection, color order, alpha blending, invalid layers and subdivision coverage. Live item conversion, registry names, cached image format, asymmetric motif direction and shader appearance remain unverified.

In an isolated client, compare a standing flag with a left stripe and a wall flag with a gradient over a contrasting charge. Check both faces during wind and contact. Confirm a captain banner still renders normally. The unload log reports pattern reads and ready passes. Reads with no ready passes indicate stock fallback.
