#pragma once
#include <span>
class Actor;
class Dimension;
class LocalPlayer;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace fishing {
void tick(LocalPlayer&,Dimension*,WeatherConfig const&,WindDomain&,std::span<Actor* const>);
void reset();
void tune(double length);
bool start(double length);
bool stop();
bool active();
}
}
