#pragma once
#include "BlockDebrisMesh.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>

class LocalPlayer;
class Dimension;
class Actor;
class BaseActorRenderContext;
namespace physics_pro {
struct WeatherConfig;
class WindDomain;
namespace debris {struct Body;}
namespace smoke {
bool start(std::filesystem::path const&);
bool stop();
// A replay seek keeps known campfires until their plume draws again.
void reset(bool seek=false);
bool active();
uintptr_t levelKey();
void tick(LocalPlayer&,Dimension*,WeatherConfig const&,WindDomain&,std::span<Actor* const>,std::span<debris::Body>,
          std::optional<debris::Vec> replayEye={});
void render(uintptr_t level,BaseActorRenderContext&);
}
}
