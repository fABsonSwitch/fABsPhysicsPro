#pragma once
#include "SnowTerrain.h"
#include "Wake.h"
class Dimension;
namespace physics_pro {
struct SnowRenderStats {
    uint64_t seen, replaced, layoutSkipped, shapeSkipped, dataSkipped, regions;
    uint64_t mode, positions, count, indices, metadata;
};
bool enableSnowRenderer(snow_terrain::Style style);
void updateSnowRenderer(Dimension* dimension,Vector eye);
bool disableSnowRenderer();
SnowRenderStats snowRendererStats();
}
