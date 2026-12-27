#pragma once
#include "BlockDebris.h"
#include "Smoke.h"

namespace physics_pro::smoke {
enum class Heat : unsigned char { Clear, Fire, Soul, Water, Lava };
class BurningDebris {
    struct Entry {uint64_t id;bool soul;};
    std::vector<Entry> previous,next;
public:
    unsigned ignited{},extinguished{},soulTicks{},samples{},limited{};
    void clear() {previous.clear();next.clear();}
    template<class Query>
    void collect(std::span<debris::Body const> bodies,std::vector<Source>& out,Query query) {
        next.clear();
        auto old=previous.begin();
        unsigned budget=8192;
        for(auto const& b:bodies) {
            if(!b.flammable || b.transientParticle || !b.collision || !valid(b.position)) continue;
            // A world appends bodies in increasing ID order and erases stably.
            while(old!=previous.end() && old->id<b.id) ++old;
            bool const lit=old!=previous.end() && old->id==b.id;
            bool soul=lit && old->soul, heat=false, wet=false;
            auto const half=b.collision->box.size().times(b.size)*.5;
            double const radius=std::min(4.,std::max(.35,std::sqrt(half.sq()))+.08);
            auto low=[&](double v){return int(std::floor(v-radius));};
            auto high=[&](double v){return int(std::floor(v+radius));};
            auto const p=b.position;
            for(int x=low(p.x);budget && x<=high(p.x);++x)
            for(int y=low(p.y);budget && y<=high(p.y);++y)
            for(int z=low(p.z);budget && z<=high(p.z);++z) {
                --budget;++samples;
                auto const cell=query(x,y,z);
                wet|=cell==Heat::Water;
                soul|=cell==Heat::Soul;
                heat|=cell==Heat::Fire || cell==Heat::Soul || cell==Heat::Lava;
            }
            if(wet) {if(lit) ++extinguished;continue;}
            if(!heat && !lit) continue;
            if(!lit) ++ignited;
            if(soul) ++soulTicks;
            next.push_back({b.id,soul});
            if(out.size()<1536) out.push_back({Kind::BurningBody,p,b.velocity*.05,
                b.id|(uint64_t(1)<<63),half*b.scale(),soul});
        }
        if(!budget) ++limited;
        previous.swap(next);
    }
};
}
