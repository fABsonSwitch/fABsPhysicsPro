#include "LiquidFlowAudio.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>
using namespace physics_pro::liquid;
static bool near(double x,double y) { return std::abs(x-y)<1.e-6; }

int main() {
    BlockKey const source{1,0,0};
    auto init=batch(source,Outlet::East,4,true).value();
    auto next=batch(source,Outlet::East,4,false).value();
    assert(init.count==128 && next.count==52 && init.spawnCell==BlockKey{});
    assert((batch(source,Outlet::Down,4,false)->spawnCell==BlockKey{1,1,0}));
    assert((batch(source,Outlet::South,4,false)->spawnCell==BlockKey{1,0,-1}));
    assert(!batch(source,Outlet(9),4,true) && !batch(source,Outlet::Up,0,true));
    assert(batch(source,Outlet::Up,INT32_MAX,true)->count==pendingLimit);
    FlowAudio f;
    std::vector<FlowCue> played;
    int draws=0;
    auto unit=[&](){return (draws++&1)?.75f:.25f;};
    auto play=[&](FlowCue c){played.push_back(c);};
    auto step=[&](Backend state=Backend::Ready,float volume=1.f,float seconds=timeStep){
        return f.advance(seconds,state,{.5,.5,.5},volume,unit,play);
    };
    assert(!step() && !draws);
    assert(!f.accepted({},0) && !f.activeCount());
    assert(f.accepted(init.spawnCell,init.count)==128 && f.activeCount()==1);
    assert(f.add(source) && f.add(source) && f.activeCount()==2);
    assert(!step(Backend::Waiting) && f.pendingCount()==128);
    assert(f.accepted(next.spawnCell,next.count)==52 && step()==2);
    assert(played.size()==2 && played[0].position.x==.5 && played[1].position.x==1.5);
    assert(near(played[0].pitch,.96) && near(played[1].pitch,1.04));
    assert(near(played[0].volume,.6+.4*180./512.) && f.remaining()==.75);
    assert(!step(Backend::Ready,1,-2.f) && f.remaining()==.75);
    for(int i=0;i<29;++i) {
        f.accepted(next.spawnCell,52);
        assert(step()==0 && !f.pendingCount());
    }
    assert(played.size()==2 && draws==2);
    f.accepted(next.spawnCell,52);
    assert(step()==2 && near(played.back().volume,.6+.4*52./512.));
    assert(f.remove(source) && !f.remove(source));
    f.accepted({},512);
    assert(!step(Backend::Unsupported,1,1) && f.remaining()==.75 && !f.pendingCount());
    assert(!step(Backend::Ready,1,1) && f.remaining()==0);
    f.accepted({},10);
    assert(!step(Backend::Failed) && !f.pendingCount());
    f.accepted({},100);
    assert(!step(Backend::Ready,.009f) && !f.pendingCount() && !f.remaining());
    f.accepted({},UINT32_MAX);
    assert(f.pendingCount()==pendingLimit && !f.accepted({},1));
    assert(step(Backend::Ready,.01f)==1 && near(played.back().volume,.01));
    f.clear();
    played.clear();
    for(int x:{10,11,16,17}) assert(f.add({x,0,0}));
    f.accepted({11,0,0},512);
    assert(step()==3 && played.size()==1 && f.waitingCount()==2 && played[0].position.x==10.5);
    assert(f.stats.close==1 && f.stats.delayed==2 && f.stats.outOfRange==1);
    for(int i=0;i<4;++i) f.levelTick(play);
    assert(played.size()==1);
    f.levelTick(play);
    assert(played.size()==2 && played.back().position.x==11.5);
    for(int i=0;i<3;++i) f.levelTick(play);
    assert(played.size()==3 && played.back().position.x==16.5 && !f.waitingCount());
    f.accepted({10,0,0},512);
    assert(step(Backend::Ready,2.f,1.f)==4 && f.waitingCount()==3);
    f.clear();
    assert(!f.waitingCount() && !f.activeCount() && !f.remaining());
    assert(!f.add({INT32_MAX,0,0}));
    for(int i=0;i<256;++i) assert(f.add({i,0,0}));
    assert(!f.add({256,0,0}));
    f.accepted({},512);
    assert(!step(Backend::Ready,std::numeric_limits<float>::quiet_NaN()));
    f.clear();
    played.clear();
    using physics_pro::Vector;
    Vector const eye{.5,.5,.5},camera{4.5,.5,.5};
    assert(flowListener(eye,camera).x==camera.x);
    assert(flowListener(eye,{9,.5,.5}).x==eye.x);
    assert(flowListener(eye,{std::numeric_limits<double>::quiet_NaN(),0,0}).x==eye.x);
    // At 14 blocks from the player, but exactly 10 from a third-person camera.
    f.accepted({14,0,0},52);
    assert(f.advance(timeStep,Backend::Ready,flowListener(eye,camera),1,unit,play)==1);
    assert(played.size()==1 && !f.waitingCount());
    // When delayed propagation reaches the listener, check their new location.
    f.accepted({14,0,0},52);
    assert(step(Backend::Ready,1,1)==1 && f.waitingCount()==1);
    for(int i=0;i<7;++i) f.levelTick(play,Vector{-3.5,.5,.5});
    assert(!f.waitingCount() && played.size()==1);
    assert(f.stats.movedAway==1 && f.stats.delayed==1 && !f.stats.outOfRange);
    f.clear();
    for(int x:{31,32,33}) f.add({x,0,0});
    f.accepted({31,0,0},512);
    assert(step(Backend::Ready,2.f)==2 && f.waitingCount()==2);
    for(int i=0;i<16;++i) f.levelTick(play,eye);
    assert(played.size()==3 && near(played.back().volume,2.) && !f.waitingCount());
    // Partial gain at a volume of two reaches less far than the saturated case.
    f.accepted({31,0,0},52);
    assert(!step(Backend::Ready,2.f,1.f) && !f.waitingCount());
    std::cout<<"Liquid flow staging, cooldown, first source, gain, pitch, range, delay, bounds and clear passed\n";
}
