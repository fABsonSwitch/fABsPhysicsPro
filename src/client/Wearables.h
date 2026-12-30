#pragma once
#include "RagdollCapture.h"

class Level;
class Player;
class BaseActorRenderContext;
namespace physics_pro::cloth {struct Collider;}
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace wearables {
void colliders(::Player& player,debris::Vec feet,std::vector<cloth::Collider>& out);
bool start();
bool stop();
void reset();
void tick(::Level&,::Dimension*,WeatherConfig const&,WindDomain&,bool smoothShading,int clothThreads);
uintptr_t levelKey();
void render(::Level& level,::BaseActorRenderContext& view,debris::Vec camera,double partial,void* context,ragdoll::native::Submit draw);
}
}
