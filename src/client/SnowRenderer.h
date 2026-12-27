#pragma once
#include "SnowTerrain.h"
#include "Wake.h"
class Dimension;
namespace physics_pro {
struct SnowRenderStats {
    uint64_t seen, replaced, layoutSkipped, shapeSkipped, dataSkipped, regions;
    uint64_t mode, positions, count, indices, metadata, haloLookups, haloMisses;
    std::array<uint64_t,4> samples, reduced;
    uint64_t closer, farther;
};
bool enableSnowRenderer(snow_terrain::Style style);
void invalidateSnowHalo();
void updateSnowRenderer(Dimension* dimension,Vector eye);
bool disableSnowRenderer();
SnowRenderStats snowRendererStats();
}
