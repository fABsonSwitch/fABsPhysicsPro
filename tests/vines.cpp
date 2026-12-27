#include "Vines.h"
#include <cassert>
#include <cstdio>

using namespace physics_pro::vines;
using physics_pro::ragdoll::Plane;
static bool near(Vec a,Vec b,double eps=1.e-7) {return (a-b).sq()<eps*eps;}
struct Scene {
    Wind field{};
    bool available=true,ground=false;
    int calls{},extra{};
    std::optional<MovingBox> actor;
    physics_pro::debris::Fluid water{};
    Wind wind(Vec) const {return field;}
    physics_pro::debris::Fluid fluid(Vec) const {return water;}
    template<class Emit> bool visit(Box bounds,Emit emit) {
        ++calls;
        assert(bounds.valid());
        if(!available) return false;
        if(ground) emit(Plane{{0,1,0},0.});
        if(actor) emit(*actor);
        for(int i=0;i<extra;++i) emit(Box{{5,5,5},{6,6,6}});
        return true;
    }
};
struct Air {
    template<class Emit> bool visit(Box,Emit) const {return true;}
};
static std::vector<Block> stem(Kind kind,int length) {
    std::vector<Block> blocks;
    for(int i=0;i<length;++i) blocks.push_back({{0,i+1,0},kind});
    return blocks;
}
static void setup() {
    assert(classify("minecraft:vine")==Kind::Vine && !classify("my_mod:vine"));
    assert(classify("cave_vines_plant")==classify("minecraft:cave_vines_head_with_berries"));
    assert(classify("weeping_vines_plant")==Kind::Weeping && classify("twisting_vines")==Kind::Twisting);
    assert(classify("pale_hanging_moss")==Kind::PaleMoss && !classify("kelp"));
    auto t=defaults(Kind::Twisting);
    assert(t.noGravity && t.bottomFixed && t.stiffness==2400 && t.damping==10);
    auto h=defaults(Kind::Vine);
    assert(h.sideConnection && !h.bottomFixed && !h.noGravity && h.stiffness==45 && h.damping==45);
    assert(!defaults(Kind::Cave).sideConnection);
    assert(inRange({-8,-64,-8},-1,-1) && inRange({23,255,-8},-1,-1));
    assert(!inRange({24,0,-8},-1,-1));
    Settings settings;
    std::array<Candidate,4> candidates{{{3,{{5,0,0},{6,1,1}}},{2,{}},{1,{}},{4,{{},{}}}}};
    settings.maxLoadedDynamicBlocks=2;
    assert(select(candidates,{},settings)==2 && candidates[0].index==1 && candidates[1].index==2);
    settings.maxLoadedDynamicBlocks=4;
    assert(select(candidates,{},settings)==3);
    settings.enabled=false;
    assert(!select(candidates,{},settings) && !inRange({8,8,8},0,0,settings));

    Chain c;
    auto a=stem(Kind::Cave,3);
    assert(!c.initialize({}) && c.expired());
    assert(c.initialize(a));
    assert(c.block(0)->cell.y==3 && !c.block(3));
    assert(near(*c.hookPosition(),{.5,4,.5}));
    assert(near(c.bounds().min,{0,1,0}) && near(c.bounds().max,{1,4,1}));
    a[1].kind=Kind::Vine;
    assert(!c.initialize(a) && c.size()==3 && !c.refresh(a[1]));
    a[1].kind=Kind::Cave;
    a[1].offset={.25,.5,.5};
    a[1].model=3;
    assert(c.refresh(a[1]) && c.block(1)->model==3);
    assert(near(*c.worldPoint(1,a[1].offset),{.25,2.5,.5}));
    assert(!c.extend({{0,4,0},Kind::Cave}) && c.extend({{0,0,0},Kind::Cave}));
    assert(!c.extend({{0,-1,0},Kind::Weeping}) && c.size()==4);
    a[1].cell.x=3;
    assert(!c.initialize(a));
    a[1].cell.x=0;
    a[1].offset.x=NAN;
    assert(!c.initialize(a) && !c.pose(0,NAN));
    assert(!c.initialize(stem(Kind::Cave,257)));
    auto moss=stem(Kind::PaleMoss,2);
    moss[0].offset={.75,.25,.25};
    moss[1].offset={.3,.6,.45};
    moss[1].size.z=0.; // planar model uses the unit-box fallback
    assert(c.initialize(moss) && near(*c.hookPosition(),{.3,3,.45}));
    Air air;
    assert(c.advance(.05,air).steps==2);
    assert(near(*c.worldPoint(0,{.75,0,.25}),*c.worldPoint(1,{.75,1,.25})));
    assert(c.initialize(stem(Kind::Vine,256)));
    assert(!c.extend({{0,0,0},Kind::Vine}));
    assert(c.advance(.3,air).steps==10 && near(c.pose(255)->position,{.5,1.5,.5}));
}
static void dynamics() {
    Scene world;
    Chain c;
    assert(c.initialize(stem(Kind::Weeping,6)));
    c.setFrozen(true);
    assert(!c.advance(.25,world).steps && !world.calls && c.frozen());
    c.setFrozen(false);
    assert(!c.advance(.012,world).steps);
    assert(c.advance(.013,world).steps==1 && world.calls==5);
    assert(near(c.pose(5)->position,{.5,1.5,.5}));
    assert(c.advance(NAN,world).invalid && c.advance(-.1,world).invalid);
    world.field={{1,0,0},.5f};
    auto const rest=c.pose(5)->position;
    assert(c.advance(.05,world).steps==2);
    assert(c.pose(5)->position.x>rest.x && near(c.pose(5,0)->position,rest));
    assert(near(c.pose(5,.5)->position,(rest+c.pose(5)->position)*.5));
    for(int i=0;i<20;++i) assert(c.advance(.05,world).steps==2);
    assert(near(*c.worldPoint(0,{.5,1,.5}),*c.hookPosition()));
    assert(c.extend({{0,0,0},Kind::Weeping}));
    for(size_t i=1;i<c.size();++i) assert(near(*c.worldPoint(i,{.5,1,.5}),*c.worldPoint(i-1,{.5,0,.5})));
    auto const before=c.pose(5)->position;
    world.available=false;
    assert(c.advance(.05,world).unavailable==1 && near(c.pose(5)->position,before));
    world.available=true;
    world.extra=129;
    assert(c.advance(.05,world).overflow && near(c.pose(5)->position,before));
    world.extra=0;
    world.field={};
    // Check the late envelope across multiple swings, not just one rest crossing.
    double peak=0.;
    for(int i=0;i<1500;++i) {
        assert(c.advance(.05,world).steps==2);
        if(i>=1300) peak=std::max(peak,(c.pose(5)->position-rest).sq());
    }
    assert(peak<(before-rest).sq()*.01);
    assert(c.initialize(stem(Kind::Twisting,3)));
    assert(c.block(0)->cell.y==1 && near(*c.hookPosition(),{.5,1,.5}));
    assert(c.extend({{0,4,0},Kind::Twisting}));
    assert(c.advance(.05,world).steps==2 && near(c.pose(3)->position,{.5,4.5,.5}));
    world.actor=MovingBox{{{-.5,2.25,0},{.05,2.75,1}},{2,0,0}};
    assert(c.advance(.025,world).contacts>0 && c.pose(1)->position.x>.5);
    assert(near(*c.worldPoint(0,{.5,0,.5}),*c.hookPosition()));
    world.actor.reset();
    for(int i=0;i<1000;++i) assert(c.advance(.05,world).steps==2);
    assert(near(c.pose(3)->position,{.5,4.5,.5},.01));
}
static void cuts() {
    Chain c,fallen;
    Scene world;
    assert(c.initialize(stem(Kind::Vine,5)));
    assert(!c.detach({0,3,0},c,{}) && !c.detach({0,3,0},fallen,{-1}));
    assert(c.detach({0,3,0},fallen,{.5f}));
    assert(c.size()==2 && fallen.size()==3 && fallen.detached() && !fallen.hookPosition());
    assert(!fallen.recheck(0) && fallen.recheck(1) && fallen.recheck(2));
    assert(fallen.block(0)->cell.y==3 && fallen.block(1)->cell.y==2 && fallen.remaining()==5.5f);
    assert(!c.detach({0,4,0},fallen,{}) && !fallen.extend({{0,0,0},Kind::Vine}));
    world.ground=true;
    unsigned contacts=0;
    for(int i=0;i<100;++i) contacts+=fallen.advance(.05,world).contacts;
    assert(contacts && near(fallen.pose(2)->position,{.5,.5,.5},.02));
    assert(fallen.advance(.25,world).steps==10);
    assert(std::abs(fallen.appearance().scale-.5f)<.001f && fallen.appearance().alpha==1.f);
    fallen.advance(.25,world);
    fallen.advance(.05,world);
    assert(fallen.expired() && !fallen.appearance().drawable());
    assert(!c.detached() && !c.expired() && c.appearance().scale==1.f);
    assert(c.initialize(stem(Kind::Twisting,1)));
    assert(c.detach({0,1,0},fallen,{0,{1,.5,0}}) && c.expired());
    assert(!fallen.recheck(0));
    Air air;
    assert(fallen.advance(.025,air).steps==1);
    assert(near(fallen.pose(0)->position,{.6125,1.5-.025*.025*9.81,.3875}));
    world.water.wet=true;
    assert(fallen.initialize(stem(Kind::Cave,1)));
    assert(fallen.detach({0,1,0},c,{}));
    assert(c.advance(.025,world).steps==1 && c.pose(0)->position.y>1.5);
    Rules rules;
    rules.linkedPhysics=false;
    assert(c.initialize(stem(Kind::Cave,1),rules));
    assert(c.detach({0,1,0},fallen,{}) && fallen.expired());
}
int main() {
    setup();
    dynamics();
    cuts();
    std::puts("Vines setup, growth, motion, contacts, cuts and cleanup passed");
}
