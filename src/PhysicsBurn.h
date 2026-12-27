#pragma once
#include "BodyFire.h"
#include "Smoke.h"

namespace physics_pro::smoke {
enum class Heat : unsigned char { Clear, Fire, Soul, Water, Lava };
}
namespace physics_pro::combustion {
using debris::Vec;
using smoke::Heat;
struct Contact {
    bool fire{},water{},soul{};
};
struct Cue {Vec point;float gain,pitch;};
struct Stats {uint64_t ignited{},extinguished{},soulTicks{},samples{},limited{},smoke{},sounds{},played{};};
struct Session {
    Stats stats{};
    std::array<Cue,2> sounds{};
    unsigned count{},budget{};
    float credit{};
    debris::Random rng{0xf1e3224au};
    bool smokeEnabled{};
    void begin(bool allowSmoke) {
        count=0;budget=8192;
        credit=std::min(2.f,credit+.05f*3.5f);
        smokeEnabled=allowSmoke;
    }
    template<class Query>
    Contact contact(Vec p,Vec half,Query& query) {
        Contact hits;
        if(!smoke::valid(p) || !half.valid()) return hits;
        double const radius=std::min(4.,std::max(.35,std::sqrt(half.sq()))+.08);
        auto low=[&](double value){return int(std::floor(value-radius));};
        auto high=[&](double value){return int(std::floor(value+radius));};
        for(int x=low(p.x);x<=high(p.x);++x)
        for(int y=low(p.y);y<=high(p.y);++y)
        for(int z=low(p.z);z<=high(p.z);++z) {
            if(!budget) {++stats.limited;return {};}
            --budget;++stats.samples;
            auto cell=query(x,y,z);
            if(cell==Heat::Water) return {false,true,false};
            hits.soul|=cell==Heat::Soul;
            hits.fire|=cell==Heat::Fire || cell==Heat::Soul || cell==Heat::Lava;
        }
        return hits;
    }
    template<class Query>
    bool observe(Clock& state,float& life,float speed,Vec p,Vec half,Vec velocity,uint64_t id,
                 std::vector<smoke::Source>& out,Query& query) {
        if(state.spent() || !(life>0) || !smoke::valid(p) || !half.valid() || !velocity.valid()) return false;
        auto const hits=contact(p,half,query);
        if(hits.water) {
            if(state.burning()) ++stats.extinguished;
            state.extinguish();
            return false;
        }
        auto unit=[&](){return float(rng.unit());};
        bool const fresh=hits.fire && state.ignite(life,speed,hits.soul,unit);
        if(!state.burning()) return false;
        if(fresh) ++stats.ignited;
        if(state.soul) ++stats.soulTicks;
        if(state.soundPulse(.05f,unit) && credit>=1.f && count<sounds.size()) {
            credit-=1.f;
            sounds[count++]={p,.35f+unit()*.25f,.3f+unit()*.7f};
            ++stats.sounds;
        }
        bool const pulse=smokeEnabled && state.smokePulse(.05f);
        if(pulse) ++stats.smoke;
        if(out.size()<1536) {
            for(int j=0;j<3;++j) half[j]=std::max(.12,half[j]);
            out.push_back({smoke::Kind::BurningBody,p,velocity*.05,id,half,state.soul,state.intensity(),pulse});
        } else ++stats.limited;
        return fresh;
    }
};
}
