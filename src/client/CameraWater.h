#pragma once
#include "SurfaceClock.h"
class Dimension;
namespace physics_pro {
bool enableWaterCamera();
bool disableWaterCamera();
void clearWaterCamera();
void updateWaterCamera(Dimension&, double x, double y, double z,
                       ExportedOcean const&, FppWaveStateV1 const&);
}
