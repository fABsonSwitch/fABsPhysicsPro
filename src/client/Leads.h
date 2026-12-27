#pragma once
#include <span>
class Actor;
class Dimension;
class LocalPlayer;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace leads {
void tick(LocalPlayer&,Dimension*,WeatherConfig const&,WindDomain&,std::span<Actor* const>);
void reset();
void setup(bool enabled,double length);
bool active();
}
}
