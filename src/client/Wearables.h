#pragma once
#include "RagdollCapture.h"

class Level;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace wearables {
bool start();
void stop();
void reset();
void tick(::Level&,::Dimension*,WeatherConfig const&,WindDomain&);
uintptr_t levelKey();
void render(uintptr_t key,double partial,void* context,ragdoll::native::Submit draw);
}
}
