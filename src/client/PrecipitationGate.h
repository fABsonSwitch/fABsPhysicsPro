#pragma once
#include <cstdint>
class Dimension;

namespace physics_pro {
struct PrecipitationGateStats {
    uint64_t frames, replaced, missingPack, suppressed;
};
// Install only on explicit opt-in. Nothing is registered by default.
bool enablePrecipitationGate();
void updatePrecipitationGate(Dimension* dimension,bool ready);
bool disablePrecipitationGate();
PrecipitationGateStats precipitationGateStats();
}
