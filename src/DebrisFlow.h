#pragma once
#include "BlockDebris.h"

namespace physics_pro::debris {
struct FlowCell {
    int kind{};
    float height{};
    bool blocked{},falling{};
    int bubble{};
};

// FlowingFluid.getFlow followed by BasicRigidBody's vertical velocity rule.
// Return by value because probe may visit another slot of the terrain cache.
template<class Probe>
Vec fluidCurrent(FlowCell p,Probe&& probe) {
    if(p.height<=0) return {};
    Vec result{};
    bool wall=false;
    constexpr int dirs[4][2]={{0,-1},{1,0},{0,1},{-1,0}};
    for(auto const& dir:dirs) {
        auto const x=dir[0],z=dir[1];
        auto const side=probe(x,0,z);
        if(p.falling && (side.blocked || probe(x,1,z).blocked)) wall=true;
        float diff=0;
        if(side.height>0) {
            if(side.kind==p.kind) diff=p.height-side.height;
        } else if(!side.blocked) {
            auto const below=probe(x,-1,z);
            if(below.kind==p.kind && below.height>0) diff=p.height-(below.height-8.f/9.f);
        }
        result.x+=double(x)*diff;
        result.z+=double(z)*diff;
    }
    auto const length=std::sqrt(result.sq());
    if(length<1.e-4) result={};
    else result=result*(1./(length*(wall?std::sqrt(37.):1.)));
    result.y=p.bubble<0 ? -2. : (p.bubble>0 ? 8. : 0.);
    return result;
}
}
