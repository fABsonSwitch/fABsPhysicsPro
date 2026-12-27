#pragma once
#include "LiquidCollision.h"
#include <optional>

namespace physics_pro::liquid {
// The Java reset value is larger than the GPU backend's absolute maximum.
// Keep the native CPU budget independent, even for customized Java values.
inline constexpr uint32_t javaParticleLimit(std::optional<int32_t> requested) {
    return uint32_t(std::clamp(requested.value_or(5242880),1,4194304));
}
inline constexpr uint32_t effectiveParticleLimit(uint32_t cpu,std::optional<int32_t> requested) {
    return std::min(cpu,javaParticleLimit(requested));
}

// Match the current client player's dimension, never the render camera.
// The existing block rules importer already translates the three Java IDs.
template<class Rules>
V worldGravity(Rules const* rules,int dimension) {
    constexpr V fallback{0,-9.81f,0};
    if(!rules || dimension<0 || size_t(dimension)>=rules->settings.dimension.size()) return fallback;
    auto const g=rules->settings.dimension[size_t(dimension)].gravity;
    if(!(std::abs(g.x)<=1.e6 && std::abs(g.y)<=1.e6 && std::abs(g.z)<=1.e6)) return fallback;
    return {float(g.x),float(g.y),float(g.z)};
}
}
