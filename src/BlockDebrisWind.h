#pragma once
#include "BlockDebris.h"
#include "WeatherField.h"

namespace physics_pro::debris::wind {
struct Stats {
    uint64_t applied{},sheltered{},columns{},reads{},unavailable{},limited{},woken{};
};

// Lifetime is one local gameplay tick, including all its fixed substeps.
// The supplied weather domain has already advanced on the client thread.
template<class Source>
class Driver : public StepEvents {
    WindShelter<> shelter;
    Source source;
    StepEvents& downstream;
    std::optional<WeatherField> weather;

    void apply(Body& b) {
        auto const p=b.position;
        if(!(b.life>1.e-10 && std::abs(p.x)<=30000000. && std::abs(p.z)<=30000000. &&
             std::abs(p.y)<=65536.) || !b.collision) return;
        int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
        auto const height=shelter.height(x,z,[&](int i,int k)->std::optional<WindColumn> {
            if(stats.columns>=2048) {++stats.limited;return {};}
            ++stats.columns;
            return source.column(i,k);
        },[&](int i,int j,int k)->std::optional<WindBlock> {
            if(stats.reads>=32768) {++stats.limited;return {};}
            ++stats.reads;
            return source.cell(i,j,k);
        });
        if(!height) {++stats.unavailable;return;}
        if(y<*height) {++stats.sheltered;return;}
        auto const kick=windVelocityDelta(source.direction(x,y,z),weather->physicalStrength);
        if(kick.x==0 && kick.y==0 && kick.z==0) return;
        auto const velocity=b.velocity+Vec{kick.x,kick.y,kick.z};
        if(!velocity.valid()) return;
        b.velocity=velocity;
        if(b.sleeping) {++stats.woken;b.sleeping=false;b.still=0;}
        ++stats.applied;
    }
public:
    Stats stats{};
    Driver(Source src,StepEvents& next)
        :source(std::move(src)),downstream(next),weather(source.state()) {
        // One cache shared by the substeps. No stale heights across ticks.
        shelter.begin(source.dimension(),0,0,0);
    }
    void drive(std::span<Body> bodies,double dt) override {
        if(weather && weather->physicalStrength>.001f)
            for(auto& b:bodies) apply(b);
        downstream.drive(bodies,dt);
    }
    void contact(Body& a,Body* b,Vec position,Vec impulse,double force) override {
        downstream.contact(a,b,position,impulse,force);
    }
    void finishStep() override {downstream.finishStep();}
};
}
