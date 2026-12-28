#pragma once
#include "Smoke.h"
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace physics_pro::smoke {
// Campfires whose stock puffs stay hidden while a replay seek rebuilds the
// custom plume. A seek clears the published frame, but not the ownership.
class SeekClaim {
    uintptr_t level{},dimension{};
    bool drawn{},running{};
    unsigned grace{};
    std::vector<Vec> camps,heard;
    static constexpr unsigned ticks=10;
    static constexpr size_t limit=256;
    void open(uintptr_t key) {
        if(level!=key) {clear();level=key;}
        running=false;
        grace=ticks;
    }
public:
    void clear() {*this={};}
    bool active() const {return level!=0;}
    // Take over from the scene that is about to be cleared.
    void hold(uintptr_t key,uintptr_t dim,std::span<Source const> sources,bool wasDrawn) {
        if(!key) {
            // The second clear of a seek has nothing new to add.
            if(level) open(level);
            return;
        }
        if(dimension && dimension!=dim) clear();
        open(key);
        dimension=dim;
        drawn=drawn || wasDrawn;
        for(auto const& src:sources) if(camp(src.kind) && camps.size()<limit &&
            std::none_of(camps.begin(),camps.end(),[&](Vec p){return (p-src.p).sq()<.01;})) camps.push_back(src.p);
    }
    // Playback asks consumers to skip one-shot effects while it catches up.
    // Remember the origin so the custom plume starts on the first live tick.
    void skip(uintptr_t key,Vec point) {
        if(!key) return;
        if(level!=key) open(key);
        Vec const cell{std::floor(point.x),std::floor(point.y),std::floor(point.z)};
        if(heard.size()<limit && std::none_of(heard.begin(),heard.end(),[&](Vec p){return (p-cell).sq()<.01;}))
            heard.push_back(cell);
    }
    bool matches(uintptr_t key,uintptr_t dim) const {return level && level==key && (!dimension || dimension==dim);}
    // First live tick returns true once, so the caller can seed its sources.
    // Give stock smoke back if the replacement has not drawn in time.
    bool tick(bool ready) {
        if(!level) return false;
        if(ready || !grace) {clear();return false;}
        --grace;
        bool const first=!running;
        running=true;
        return first;
    }
    bool owns(uintptr_t key,Vec point) const {
        // While held after a seek nothing new can draw. Hide stock smoke only
        // where our plume was already proven to draw in this replay.
        if(!level || level!=key || (!running && !drawn)) return false;
        return std::any_of(camps.begin(),camps.end(),[&](Vec p){return insideSmokeSource(point,p);}) ||
               std::any_of(heard.begin(),heard.end(),[&](Vec p){
                   return std::floor(point.x)==p.x && std::floor(point.z)==p.z && std::abs(point.y-p.y)<=1.5;
               });
    }
    std::span<Vec const> sources() const {return camps;}
    std::span<Vec const> origins() const {return heard;}
    // Remembered puffs are block lookup hints, never live particle events.
    // Keep the 256 live hints, then at most 256 camps and 512 puff cells.
    template<class Queue> void seed(Queue& pending) const {
        for(auto p:camps) pending.push_back({p,false});
        for(auto p:heard) {
            pending.push_back({p,false});
            pending.push_back({p-Vec{0,1,0},false});
        }
    }
};
}
