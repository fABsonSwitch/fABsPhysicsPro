#pragma once
#include "BlockDebris.h"
#include "PhysicsBurn.h"

namespace physics_pro::smoke {
class BurningDebris {
public:
    uint64_t ignited{},extinguished{},soulTicks{},samples{},limited{};
    template<class Query>
    void collect(std::span<debris::Body> bodies,std::vector<Source>& out,Query query,
                 combustion::Session* shared=nullptr) {
        combustion::Session local;
        if(!shared) local.begin(false);
        auto& session=shared?*shared:local;
        auto const before=session.stats;
        for(auto& b:bodies) {
            if(!b.flammable || b.transientParticle || !b.collision || !valid(b.position)) continue;
            if(b.fireId!=b.id) {b.fireId=b.id;b.fire.extinguish();}
            auto const half=b.collision->box.size().times(b.size)*.5;
            float remaining=float(b.life);
            if(session.observe(b.fire,remaining,float(b.despawn),b.position,half,b.velocity,
                               b.id|(uint64_t(1)<<63),out,query)) b.life=remaining;
        }
        ignited+=session.stats.ignited-before.ignited;
        extinguished+=session.stats.extinguished-before.extinguished;
        soulTicks+=session.stats.soulTicks-before.soulTicks;
        samples+=session.stats.samples-before.samples;
        limited+=session.stats.limited-before.limited;
    }
};
}
