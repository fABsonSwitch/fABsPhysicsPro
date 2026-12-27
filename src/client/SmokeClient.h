#pragma once
#include <cstdint>
#include <filesystem>
#include <span>

class LocalPlayer;
class Dimension;
class Actor;
class BaseActorRenderContext;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace smoke {
bool start(std::filesystem::path const&);
bool stop();
void reset();
bool active();
uintptr_t levelKey();
void tick(LocalPlayer&,Dimension*,WeatherConfig const&,WindDomain&,std::span<Actor* const>);
void render(uintptr_t level,BaseActorRenderContext&);
}
}
