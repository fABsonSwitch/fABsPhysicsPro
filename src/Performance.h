#pragma once
#include "PhysicsJobs.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace physics_pro::performance {
inline constexpr int weatherMaximum=113*12*7;
inline constexpr int bannerMaximum=24;
inline constexpr int pairMaximum=128;
struct Limits {
    bool cleanupOutsideRange=false;
    int collisionChecksPerBody=pairMaximum;
    int weatherParticles=weatherMaximum;
    int weatherSpawnsPerTick=weatherMaximum;
    int activeBanners=bannerMaximum;
    int cpuThreads=0,clothThreads=0;

    int weatherTarget(int target) const {
        return std::clamp(target,0,weatherParticles);
    }
    int weatherBirths(int target,int live) const {
        return std::clamp(weatherTarget(target)-live,0,weatherSpawnsPerTick);
    }
};

// Called on the level thread before sampling grabs or advancing a substep.
// Budget removals are silent. Keep the held body, then the newest survivors,
// preserving ID order for interpolation and stable collision processing.
template<class Body,class Outside>
size_t trim(std::vector<Body>& active,size_t cap,uint64_t held,bool cleanup,Outside outside) {
    auto const before=active.size();
    if(!cap) active.clear();
    else {
        if(cleanup) std::erase_if(active,[&](auto const& body){return body.id!=held && outside(body);});
        if(active.size()>cap) {
            size_t excess=active.size()-cap;
            std::erase_if(active,[&](auto const& body){
                if(!excess || body.id==held) return false;
                --excess;
                return true;
            });
        }
    }
    return before-active.size();
}

// For a reduced simulation cap, evict the most distant cached flags first.
// Excess flags fall back to the normal block actor pass.
template<class Flags,class Distance>
void limitFlags(Flags& flags,size_t count,Distance distance) {
    while(flags.size()>count) {
        auto farthest=std::max_element(flags.begin(),flags.end(),[&](auto const& a,auto const& b){
            return distance(a.second)<distance(b.second);
        });
        flags.erase(farthest);
    }
}
}
