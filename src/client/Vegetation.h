#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
class Block;
class Actor;
class LocalPlayer;
class Dimension;
class BaseActorRenderContext;
namespace physics_pro {
class WindDomain;
struct WeatherConfig;
namespace vegetation {
bool start(std::filesystem::path const& config);
bool stop();
void reset();
bool active();
bool ownsBreak(::Block const& previous);
uintptr_t levelKey();
void tick(::LocalPlayer&,::Dimension*,WeatherConfig const&,WindDomain&,std::span<Actor* const> actors);
void render(uintptr_t level,::BaseActorRenderContext& context);
}
}
