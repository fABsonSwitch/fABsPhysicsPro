#pragma once
#include "WeatherScene.h"
#include <array>
#include <utility>

namespace physics_pro::replay {
// Save the two most recent views we left. Moving the solver on seek avoids
// copying thousands of particles on every tick. No engine resources are held.
class RainHistory {
    struct Point {
        uintptr_t dimension{};
        int64_t tick=-1;
        Vector eye{};
        bool matches(uintptr_t id,int64_t at,Vector pos) const {
            return dimension==id && id && tick==at && at>=0 &&
                   std::abs(eye.x-pos.x)<.5 && std::abs(eye.y-pos.y)<.5 && std::abs(eye.z-pos.z)<.5;
        }
    } current;
    struct Entry {Point point;WeatherScene scene;};
    std::array<Entry,2> entries;
    unsigned next{};
public:
    void mark(uintptr_t id,int64_t tick,Vector eye) {current={id,tick,eye};}
    bool covers(uintptr_t id,int64_t tick,Vector eye) const {return current.matches(id,tick,eye);}
    void leave(WeatherScene& live) {
        if(current.dimension && current.tick>=0 && live.liveCount()) {
            entries[next]={current,std::move(live)};
            next=1-next;
        }
        current={};
    }
    bool restore(WeatherScene& live,uintptr_t id,int64_t tick,Vector eye) {
        for(unsigned i:{1-next,next}) {
            auto& entry=entries[i];
            if(!entry.point.matches(id,tick,eye))continue;
            current=entry.point;
            live=std::move(entry.scene);
            entry.point={};
            next=i;
            live.begin(id); // drop prior impact events, retain the particles
            return true;
        }
        return false;
    }
};
}
