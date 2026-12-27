#include "BlockDebrisWater.h"
#include <cassert>
#include <cstdio>
#include <limits>

namespace d=physics_pro::debris;
int main() {
    d::Impact hit{{2.,64.5,-3.5},4.,-4.52,19};
    assert(!d::waterEntry(hit,2.f,true,true).ripple);
    hit.speed=std::nextafter(4.52f,5.f);
    auto tiny=d::waterEntry(hit,.06f,true,true);
    assert(tiny.ripple && tiny.ripple->strength==-1 && tiny.ripple->radius==.35f);
    assert(tiny.ripple->kind==FPP_RADIAL && tiny.ripple->softness==.28f && tiny.ripple->width==.42f);
    assert(tiny.ripple->x==2 && tiny.ripple->y==64.5 && tiny.ripple->z==-3.5);
    assert(!tiny.splash.count && !tiny.spray);
    assert(!d::waterEntry(hit,std::nextafter(.4f,0.f),true,true).splash.count);
    auto edge=d::waterEntry(hit,.4f,true,false);
    assert(edge.ripple && edge.ripple->radius==.8f && !edge.spray && edge.splash.count==30);
    auto cue=physics_pro::splashCue(physics_pro::ImpactKind::Entry,edge.splash,edge.position,0.,.5f,.25f);
    assert(cue && cue->pitch==.8f && cue->volume==.125f);
    auto mid=d::waterEntry(hit,1.f,false,true);
    assert(!mid.ripple && mid.spray && mid.splash.count==46 && mid.splash.surfaceOffset==0.);
    assert(std::abs(mid.splash.strength-.41875)<1.e-14);
    int drops=0;
    physics_pro::emitImpact(mid.position,mid.splash,.25,{},[]{return .5f;},
        [&](physics_pro::Splash const& s){assert(std::isfinite(s.velocity.y));++drops;});
    assert(drops==46);
    auto high=d::waterEntry(hit,5.f,true,true);
    assert(high.splash.count==75 && high.splash.strength==.7 && high.ripple->radius==10.f);
    assert(!d::waterEntry(hit,5.f,false,false).splash.count);
    assert(!d::waterEntry(hit,std::numeric_limits<float>::infinity(),true,true).ripple);
    d::Body body;
    body.shape=d::mesh::cube();
    body.size={1.,.25,.5};body.id=19;
    body.rotation.advance({3,4,2},.125);
    assert(d::waterRadius(body)==float(std::sqrt(.75)));
    auto visual=d::waterEntry(hit,{&body,1},true,true);
    assert(visual.ripple && visual.ripple->radius==2*d::waterRadius(body) && visual.splash.count==43);
    body.sleeping=true;
    assert(!d::waterEntry(hit,{&body,1},true,true).ripple);
    hit.id=20;
    assert(!d::waterEntry(hit,{&body,1},true,true).ripple);
    hit.speed=std::numeric_limits<double>::quiet_NaN();
    assert(!d::waterEntry(hit,1.f,true,true).ripple);
    std::puts("Debris entry thresholds, radial impulse, audio, spray and visual radius passed.");
}
