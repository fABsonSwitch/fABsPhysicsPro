#pragma once
#ifdef LL_PLAT_C
#include <cstdint>

namespace physics_pro {

// No automatic registration. Observe records coverage without changing a draw.
// Tilt adds the scoped rotation only for a verified camera-relative pivot.
enum class BoatRenderMode : std::uint8_t { Observe, Heave, Tilt };
struct BoatRenderStats {
    std::uint64_t boats{},chestBoats{},poses{},relativeFrames{},identityFrames{},shifted{},tilted{};
    std::uint64_t riders{},riderTilts{},cameraLifts{};
    std::uint64_t maskDraws{},maskShifts{},pending{};
};

void updateBoatMasks();
bool enableBoatRender(BoatRenderMode mode=BoatRenderMode::Observe);
bool disableBoatRender();
BoatRenderStats boatRenderStats();
} // namespace physics_pro
#endif
