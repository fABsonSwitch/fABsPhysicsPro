#include "BlockDebrisWind.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro;
using namespace physics_pro::debris;
struct Source {
    float strength=1;
    uintptr_t dimension() const {return 1;}
    auto state() const {return std::optional{WeatherField{1.f,1.f,1.f,strength,0}};}
    std::optional<WindColumn> column(int x,int) const {
        if(x==3) return {};
        return WindColumn{-64,320,6};
    }
    std::optional<WindBlock> cell(int x,int y,int) const {
        if(x==4) return {};
        if(y==6) return WindBlock{true};
        if(y==5) return WindBlock{false,x==-1,x!=-1};
        return WindBlock{false,false,false,true,false};
    }
    Vector direction(int,int,int) const {return {2.,.5,-1.};}
};
struct Next : StepEvents {
    unsigned calls{},hits{},steps{};
    void drive(std::span<Body>,double) override {++calls;}
    void contact(Body&,Body*,Vec,Vec,double) override {++hits;}
    void finishStep() override {++steps;}
};
int main() {
    Next sink;
    wind::Driver<Source> forces(Source{},sink);
    Body sample;
    sample.id=1;sample.life=1;sample.position={-.1,4.,0};sample.sleeping=true;
    sample.shape=sample.collision=mesh::cube();sample.size={1,1,1};
    std::array<Body,6> bodies{sample,sample,sample,sample,sample,sample};
    bodies[1].size={.1,.1,.1};
    bodies[2].position={0,4.9,0};
    bodies[3].position={3,20,0};
    bodies[4].position={4,20,0};
    bodies[5].life=0;
    forces.drive(bodies,.025);
    forces.finishStep();
    Vec const expected{2*.35f,.5f*.35f*.2f,-.35f};
    assert((bodies[0].velocity-expected).sq()<1.e-15);
    assert((bodies[1].velocity-expected).sq()<1.e-15);
    for(size_t i=2;i<bodies.size();++i) assert(bodies[i].velocity.sq()==0);
    assert(forces.stats.applied==2 && forces.stats.woken==2 &&
           forces.stats.sheltered==1 && forces.stats.unavailable==2 && forces.stats.columns==4);
    forces.drive(bodies,.01);
    assert((bodies[0].velocity-expected*2.).sq()<1.e-15);
    assert(forces.stats.woken==2 && forces.stats.columns==6);
    forces.contact(bodies[0],nullptr,{},{},0);
    assert(sink.hits==1 && sink.calls==2 && sink.steps==1);
    wind::Driver<Source> muted(Source{.001f},sink);
    muted.drive(bodies,.025);
    assert(muted.stats.applied==0 && muted.stats.columns==0 && sink.calls==3);
    World world;
    world.config.dimension[0].gravity={};
    sample.mode=Mode::Particles;sample.name="minecraft:stone";sample.uvSize=.25;
    assert(world.admitParticle(sample));
    Air air;
    world.advance(.05,0,air,[](Impact){},&forces);
    assert((world.bodies().front().velocity-expected*2.).sq()<1.e-15 && sink.steps==3);
    std::puts("Wind matching, shelter, leaves, missing columns, activation, mass independence and callback chaining passed");
}
