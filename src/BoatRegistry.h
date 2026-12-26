#pragma once
#include <string_view>

namespace physics_pro {
void enableBoats();
void disableBoats();
bool hasCustomBoats();
bool customBoat(std::string_view id);
}
