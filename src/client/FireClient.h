#pragma once
#include <cstdint>
#include <filesystem>
#include <span>

class Actor;
class LocalPlayer;
class Dimension;
class BaseActorRenderContext;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace smoke {struct Source;struct Settings;class Domain;}
namespace flames {
bool start(std::filesystem::path const& path);
bool stop();
bool active();
float emberAmount();
bool burnsBodies();
bool replacesActor(Actor& actor);
void reset();
uintptr_t levelKey();
void tick(LocalPlayer&,Dimension*,WeatherConfig const&,WindDomain&,
          std::span<smoke::Source const>,smoke::Domain const& smokeDomain,std::span<Actor* const> actors);
void render(uintptr_t level,BaseActorRenderContext&);
}
}
