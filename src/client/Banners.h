#pragma once
#include "RagdollCapture.h"

class Level;
class BaseActorRenderContext;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace debris {bool drawFlag(::BaseActorRenderContext&,ragdoll::native::Batch const&);}
namespace banners {
void tune(double range,bool smooth);
bool start(double range,bool smooth);
bool stop();
void reset();
void tick(::Level&,::Dimension*,WeatherConfig const&,WindDomain&,int maximum,int clothThreads);
}
}
