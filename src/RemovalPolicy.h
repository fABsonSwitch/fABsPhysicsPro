#pragma once
#include <cstddef>
#include <cstdint>
#include <unordered_map>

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
// v190b watches each player's health and reacts once when it reaches zero,
// with or without PvP compatibility. A respawned player can react again.
// A player first seen dead, or not seen alive recently, never does.
class PlayerDeaths {
    std::unordered_map<uint64_t,uint64_t> seen;
public:
    void alive(uint64_t id,uint64_t now) {
        if(id && (seen.size()<capacity || seen.contains(id))) seen.insert_or_assign(id,now);
    }
    bool pending(uint64_t id,uint64_t now) const {
        auto const it=seen.find(id);
        return it!=seen.end() && fresh(now,it->second);
    }
    bool consume(uint64_t id,uint64_t now) {
        bool const due=pending(id,now);
        seen.erase(id);
        return due;
    }
    void prune(uint64_t now) {std::erase_if(seen,[&](auto const& it){return !fresh(now,it.second);});}
    void clear() {seen.clear();}
    size_t size() const {return seen.size();}
};
}
