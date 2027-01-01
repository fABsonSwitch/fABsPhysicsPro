#pragma once
#include "SnowTerrain.h"
#include <cstdint>

class Level;
namespace physics_pro {
struct SnowCameraClipStats {
    uint64_t ticks{},cameraEntities{},entityApis{},globalApis{},installed{},failed{};
    uint64_t calls{},owned{},otherThread{},thirdPerson{},localTarget{},eligible{};
    uint64_t blocked{},complete{},hits{},shorter{},adjusted{},errors{};
    int perspective{};
    snow_terrain::Point from{},to{},eye{};
    double vanillaDistance{},snowDistance{};
};

// Refresh on the client level tick. Default observation never changes a ray.
bool startSnowCameraClip(Level& level,snow_terrain::Style style,bool adjust=false,
                         snow_terrain::SnowModulation const* modulation=nullptr);
void suspendSnowCameraClip();
bool stopSnowCameraClip();
SnowCameraClipStats snowCameraClipStats();
}
