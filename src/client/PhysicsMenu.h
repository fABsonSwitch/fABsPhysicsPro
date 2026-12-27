#pragma once
#include <filesystem>

namespace physics_pro::menu {
struct Changes;
bool take(Changes& changes);
void start(std::filesystem::path const& directory) noexcept;
void stop() noexcept;
}
