#pragma once
#include "SurfaceClock.h"
class Dimension;
class Actor;
namespace physics_pro {
namespace fft { struct Frame; }
bool debrisWave(Dimension&,double x,double y,double z,FppWaveSampleV1&);
double waterTargetOffset(Actor& player,float alpha);
void beginWaterActors(Dimension*,bool sticky);
void observeWaterActor(Actor&);
void finishWaterActors();
float entityLift(Actor const&,float alpha);
bool enableWaterCamera();
bool disableWaterCamera();
void clearWaterCamera();
void updateWaterCamera(Dimension&, double x, double y, double z,
                       ExportedOcean const&, FppWaveStateV1 const&, fft::Frame const&);
}
