#include "BlockDebrisSound.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace physics_pro::debris::sound;
int main() {
    assert(delayTicks({6,8,0},{})==0u);
    assert(delayTicks({std::nextafter(10.,11.),0,0},{})==5u);
    assert(delayTicks({0,0,11.999},{})==5u);
    assert(delayTicks({-8,8,4},{})==6u);
    assert(delayTicks({29000016,0,0},{29000000,0,0})==8u);
    assert(delayTicks({std::nextafter(18.,0.),0,0},{})==8u);
    assert(delayTicks({1.e20,0,0},{})==2147483647u);
    assert(!delayTicks({},{std::numeric_limits<double>::quiet_NaN(),0,0}));
    constexpr uint64_t now=1000000000;
    Point points[]{{{.01,0,0},{1,2,3}},{{0,0,.05},{3,4,5}},{{0,0,.05},{8,9,10}}};
    Source a{Material{7}},b{Material{8}},c{Material{9}};
    Contacts play;
    assert(!play.contact(false,points,&a,&b,now,1,.5f));
    assert(!play.contact(true,points,&a,&b,now,.0099f,.5f));
    assert(a.last==0 && b.last==0);
    auto cue=play.contact(true,points,&a,&b,now,1,.5f,{5,10,15});
    assert(cue && cue->key==7 && cue->volume==.25f && cue->pitch==1 && cue->position.x==8);
    assert(a.last==now && b.last==now);
    assert(!play.contact(true,points,&c,nullptr,now,1,.5f) && c.last==0);
    play.finishStep();
    assert(!play.contact(true,points,&a,&b,now+cooldownNs,1,.5f));
    assert(play.contact(true,points,&a,&b,now+cooldownNs+1,1,.5f));
    play.finishStep();
    Source absent{};
    auto second=play.contact(true,points,&absent,&c,now,20,0);
    assert(second && second->key==9 && second->volume==1 && second->pitch==.85f);
    play.finishStep();
    a={Material{3,1,false}};b={Material{4}};
    assert(!play.contact(true,points,&a,&b,now,1,0) && b.last==now);
    Point many[65]{};
    many[64]=points[1];
    Source fresh{Material{17}};
    assert(!play.contact(true,many,&fresh,nullptr,now,1,0));
    many[0].impulse.x=std::numeric_limits<double>::infinity();
    many[1]=points[0];
    auto quiet=play.contact(true,many,&fresh,nullptr,now,1,0);
    assert(quiet && std::abs(quiet->volume-.0135135135f)<1.e-7);
    Contacts delayed(true);
    a={Material{3}};
    assert(delayed.contact(true,points,&a,nullptr,now,1,0));
    for(int i=0;i<19;++i) delayed.finishStep();
    assert(!delayed.contact(true,points,&a,nullptr,now*2,1,0));
    delayed.finishStep();
    assert(delayed.contact(true,points,&a,nullptr,now*2,1,0));
    std::puts("Contact thresholds, strongest point, cooldown, remapping, source priority, budget and delay passed.");
}
