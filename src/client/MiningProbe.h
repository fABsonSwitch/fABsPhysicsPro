#pragma once
#include <filesystem>
class Level;
class Dimension;
namespace physics_pro::debris::mining::probe {
void start(std::filesystem::path const& directory);
void observe(::Level&,::Dimension&);
void leave();
bool stop();
}
