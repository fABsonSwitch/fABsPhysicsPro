#pragma once
#include <cstdint>

namespace physics_pro::ragdoll::removal {
// v190b handles nearby creeper and dragon removals even when PvP is off.
inline bool eligible(bool pvp, bool explosive, bool living, bool invisible, double distanceSquared) {
    return (pvp || explosive) && living && !invisible && distanceSquared>=0. && distanceSquared<40.*40.;
}
inline constexpr uint64_t refresh=4, expiry=10;
inline constexpr unsigned capacity=64, perFrame=8;
inline bool fresh(uint64_t now,uint64_t captured) {
    return now>=captured && now-captured<=expiry;
}
}
