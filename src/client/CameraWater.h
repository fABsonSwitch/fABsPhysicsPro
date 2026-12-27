#pragma once
#include "SurfaceClock.h"
class Dimension;
class Actor;
namespace physics_pro {
double waterTargetOffset(Actor& player,float alpha);
bool enableWaterCamera();
bool disableWaterCamera();
void clearWaterCamera();
void updateWaterCamera(Dimension&, double x, double y, double z,
                       ExportedOcean const&, FppWaveStateV1 const&);
}
