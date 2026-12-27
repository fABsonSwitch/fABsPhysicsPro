#include "RagdollPolicy.h"
#include <cassert>
#include <cstdio>

namespace rg=physics_pro::ragdoll;
namespace p=rg::policy;
using rg::Vec;
static bool near(Vec a,Vec b) {return (a-b).sq()<1.e-22;}
static void placement() {
    assert(near(*p::origin({2,3,4},{4,1,8},.25f,{3,-1,0}),{5.5,1.5,5}));
    assert(!p::origin({},{},-1.f));
    auto const quiet=p::launchVelocity({3,7,6},{.1,.2,-.4});
    assert(quiet && near(*quiet,{1,2,-4}));
    auto const close=p::launchVelocity({3,7,6},{.1,.2,-.4},Vec{0,11,2});
    assert(close && near(*close,Vec{1,2,-4}+Vec{3,2,4}*(5./std::sqrt(29.))));
    assert(near(*p::launchVelocity({},{},Vec{}),{0,5,0}));
    assert(near(*p::launchVelocity({},{},Vec{0,7.999,0}),{0,5,0}));
    assert(near(*p::launchVelocity({},{},Vec{0,8,0}),{}));
    assert(near(*p::launchVelocity({},{},Vec{6,6,0}),{}));
    double const bad=std::numeric_limits<double>::quiet_NaN();
    assert(!p::launchVelocity({},{bad,0,0}));
    assert(!p::launchVelocity({},{},Vec{0,bad,0}));
}
static void launch() {
    rg::Part parts[3]{};
    rg::Connection edges[]{{0,1},{2,0,true,true}};
    auto rig=rg::load(parts,edges).value();
    rg::Seed seeds[3]{};
    seeds[0].velocity={2,3,4};
    seeds[2].angular={1,2,3};
    float const channel[]{0,.25f,.5f,.75f,.125f,.875f};
    unsigned count=0;
    auto random=[&] {assert(count<6);return channel[count++];};
    assert(p::applyLaunch(rig,seeds,{std::nextafter(.1,0.),0,0},random));
    assert(!count && near(seeds[0].velocity,{2,3,4}));
    // In double precision .1*.1 lies immediately above literal .01.
    assert(p::applyLaunch(rig,seeds,{.1,0,0},random));
    assert(count==6 && near(seeds[0].velocity,{double(.1f),0,0}));
    assert(near(seeds[1].angular,{-5,-2.5,0}) && near(seeds[0].angular,{2.5,-3.75,3.75}));
    assert(near(seeds[2].angular,{1,2,3}) && near(seeds[2].velocity,{}));
    assert(!p::applyLaunch(rig,seeds,{4,5,6},[&]{return ++count==12?1.f:.1f;}));
    assert(near(seeds[1].angular,{-5,-2.5,0}));
    rig.bodies[1]=rig.bodies[0];
    assert(!p::applyLaunch(rig,seeds,{1,1,1},random));
}
static void settings() {
    auto defaults=p::resolve(true,{});
    assert(defaults && defaults->settings.mode==rg::Mode::Articulated);
    assert(defaults->settings.mobRagdollLimit==16 && defaults->animation.speed==.5f);
    assert(*rg::sampleLifetime(defaults->settings,.5f,defaults->animation.speed)==5.5f);
    assert(!p::resolve(false,{}));
    for(auto ordinal:{1u,2u,3u,4u,8u,256u}) assert(!p::resolve(true,{},{ordinal}));
    auto custom=p::resolve(true,{},{7,100.,0.,p::Animation{.75f,p::AnimationType::Vanish}});
    assert(custom && custom->settings.mode==rg::Mode::BreakableBlood && custom->settings.lifetime==4.);
    assert(custom->settings.variance==0. && custom->animation.speed==.75f);
    assert(p::breakCount(custom->settings,0)==8 && p::breakCount(custom->settings,11)==19);
    custom->settings.jointBlood=.5f;
    assert(p::breakCount(custom->settings,11)==9 && !p::breakCount(custom->settings,12));
    auto inherited=p::resolve(true,*custom,{5,.1,30.});
    assert(inherited && *rg::sampleLifetime(inherited->settings,0,inherited->animation.speed)==.75f);
    assert(inherited->settings.variance==0. && inherited->settings.mode==rg::Mode::BreakableBlood);
    assert(!p::breakCount(p::resolve(true,*custom,{6})->settings,2));
    assert(!p::breakCount(defaults->settings,0));
    custom->settings.jointBlood=-1.f;
    assert(!p::breakCount(custom->settings,1));
    assert(!p::resolve(true,{},{0,-1.}));
}
static void despawn() {
    using Kind=p::AnimationType;
    auto const normal=p::appearance(1.);
    assert(normal.scale==1.f && normal.alpha==1.f);
    auto const shrink=p::appearance(.125f);
    auto const vanish=p::appearance(.125f,{.5f,Kind::Vanish});
    auto const both=p::appearance(.125f,{.5f,Kind::ShrinkAndVanish});
    assert(shrink.scale==.25f && shrink.alpha==1.f);
    assert(vanish.scale==1.f && vanish.alpha==.25f);
    assert(both.scale==.25f && both.alpha==.25f);
    assert(p::appearance(.1f,{0.f}).scale==1.f && p::appearance(0.f,{0.f}).scale==0.f);
    auto const peak=p::appearance(.125f,{.5f,Kind::ShrinkAndVanish},[](float t){return t*5.f;});
    assert(peak.scale==1.25f && peak.alpha==1.f);
    assert(p::startDespawn(5.f)==.5f && p::startDespawn(.125f)==.125f);
    assert(p::despawning(.5f) && !p::despawning(.5001f));
    assert(!p::expired(p::tick(.125f,.125)) && p::expired(p::tick(0.f,.025)));
    assert(p::appearance(0.f).scale==0.f && p::tick(1.f,-.5)==1.f);
}
int main() {
    placement();launch();settings();despawn();
    std::puts("ragdoll policy passed: placement, launch thresholds, inherited settings, joint counts and despawn");
}
