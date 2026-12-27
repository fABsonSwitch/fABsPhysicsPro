#ifdef NDEBUG
#undef NDEBUG
#endif
#include "Waterline.h"
#include "BoatRegistry.h"
#include <cassert>
#include <cstdio>
#include <limits>

namespace line=physics_pro::waterline;
namespace ocean=physics_pro::classic;
namespace {
bool close(double a,double b) {return std::abs(a-b)<1.e-11;}

void rangeAndFog() {
    using line::Fog;
    ocean::OceanColumn column{2,false,false,2,5};
    assert(line::contains(4.99,13.,column) && !line::contains(5.,13.,column));
    assert(line::contains(-1.99,13.,column) && !line::contains(-2.,13.,column));
    assert(line::contains(6.5,13.,{32}) && !line::contains(std::nextafter(6.5,7.),13.,{32}));
    assert(line::contains(-6.5,13.,{32}) && !line::contains(-6.5001,13.,{32}));
    assert(line::contains(0.,0.,{1}) && !line::contains(.001,0.,{1}));
    assert(!line::contains(0.,13.,{}) && !line::contains(0.,13.,{32,true}));
    assert(line::contains(0.,13.,{0,false,true,3,4}));
    assert(!line::contains(NAN,13.,column) && !line::contains(1.,NAN,column));
    constexpr double still=62.+8./9.;
    auto wet=line::classify(std::nextafter(still,62.),62,0.,0.);
    auto dry=line::classify(still,62,0.,0.);
    assert(wet.submerged && !dry.submerged);
    assert(wet.fog(Fog::None,true)==Fog::Water && wet.fog(Fog::None,false)==Fog::None);
    assert(dry.fog(Fog::Water,true)==Fog::None && dry.fog(Fog::Other,true)==Fog::Other);
    assert(line::Result{}.fog(Fog::Water,true)==Fog::Water);
    assert(!line::classify(62.,62,NAN,0.).inRange);
    line::Result layers;
    layers.add({true,false,-.75});
    layers.add({true,true,.75});
    assert(layers.submerged && layers.offset==-.75);
    layers.add({true,false,1.25});
    assert(layers.submerged && layers.offset==1.25);
}

void waves(FppWaveApiV1 const* api) {
    ocean::OceanMask mask;
    auto sea=[](int,int,int){return 32;};
    mask.update(0,0,62,8,sea);
    auto const measured=mask.column(-2,2);
    assert(measured.clearance==32 && measured.depth==32 && measured.height==32);
    assert(mask.column(400,400).clearance==0);
    auto state=ocean::initialState;
    auto at=[&](double y){
        return line::sampleLayer({-1.25,y,2.125},mask,measured,api,state,0,0);
    };
    assert(mask.texture(-1.25,2.125)==239.f/255.f);
    // Independent 13-band WaveFunction references at times 0, 1, 4 seconds.
    assert(close(at(62.).offset,-.31115145135683964));
    state.ocean_time=1.;
    assert(close(at(62.).offset,4.102264518348424));
    auto crest=at(66.);
    assert(crest.inRange && crest.submerged && close(crest.offset,4.102264518348424*2.5/5.5));
    assert(66.>62.+8./9.+crest.offset); // fog uses the higher unwarped level
    assert(!at(67.).submerged && at(68.5).inRange && !at(68.501).inRange);
    state.ocean_time=4.;
    auto trough=at(62.);
    assert(close(trough.offset,-3.964334732118546) && !trough.submerged);
    FppWavePointV1 point{-1.25,62.,2.125,0,0,62,239.f/255.f};
    FppWaveSampleV1 force{};
    assert(api->sample(&state,&point,&force) && force.contact==FPP_WAVE_INSIDE);
    assert(at(58.).submerged);
    auto const p=line::Point{-1.25,62.,2.125};
    assert(!line::sampleLayer(p,mask,{32},api,state,INT32_MAX,0).inRange);
    assert(!line::sampleLayer(p,mask,{32},nullptr,state,0,0).inRange);
    assert(!line::sampleLayer({INFINITY,62.,2.},mask,{32},api,state,0,0).inRange);
    state.ocean_time=NAN;
    assert(!at(62.).inRange);
    state=ocean::initialState;
    mask.invalidate(-2,2); // floor(-1.25), not truncation
    mask.update(0,0,62,8,sea,0);
    assert(!at(62.).inRange);
    mask.update(0,0,62,8,[](int,int,int){return 1;});
    // A single shallow column still interpolates the deeper diagonal.
    assert(mask.texture(p.x,p.z)>0.f);
    mask.clear();
    mask.update(0,0,62,8,[](int,int,int){return 1;});
    auto const flat=line::sampleLayer(p,mask,{1},api,state,0,0);
    assert(flat.inRange && flat.submerged && flat.offset==0.);
    assert(!line::sampleLayer({-1.25,63.,2.125},mask,{1},api,state,0,0).inRange);
    mask.clear();
    assert(!at(62.).inRange);
}

void motion() {
    line::EntityMotion e;
    assert(e.tick(1.) && close(e.motion.offset,.1446));
    assert(e.tick(-1.) && close(e.motion.velocity,(.1446-.041)*.95) && e.motion.airborne);
    assert(e.tick(.5,true) && !e.motion.airborne && e.motion.offset==.5 && e.motion.velocity!=0.);
    auto const before=e.motion.offset;
    assert(!e.tick(NAN) && e.motion.offset==before);
    line::Heave h{-.25,.75};
    line::Point eye{3.,64.,-2.};
    auto const shifted=h.align(eye,.5f,true);
    assert(shifted.y==64.25 && shifted.x==eye.x && shifted.z==eye.z);
    assert(h.cullingOffset()==.75 && h.interpolated(.5f)==.25);
    assert(h.align(eye,.5f,false).y==64.);
    assert(h.align(eye,.5f,true,true).y==64.);
    assert(h.align(eye,.5f,true,false,true).y==64.);
}

void picking() {
    line::Pick p{};
    p.eye={10.,64.,-1.};
    p.view={.6,0.,-.8};
    p.actor={{8.,61.,-4.},{12.,63.,0.}};
    p.alpha=.25f;
    p.reach=5.;
    int calls=0;
    line::Point sampled{};
    auto query=[&](line::Point body) {
        ++calls;
        sampled=body;
        return line::Result{true,false,-.375};
    };
    assert(!line::blockRay(p,true,query) && calls==0);
    p.adjustHitbox=true;
    assert(!line::blockRay(p,false,query) && calls==0);
    auto ray=line::blockRay(p,true,query);
    assert(ray && calls==1 && !ray->includeFluids);
    assert(sampled.x==9. && sampled.y==61.5 && sampled.z==-3.);
    assert(ray->from.y==63.625 && ray->to.y==63.625 && ray->to.x==13. && ray->to.z==-5.);
    p.includeFluids=true;
    p.vehicle=line::Movement{{-5.,60.,8.},{-1.,62.,12.}};
    p.shipOffset=line::Point{2.,1.,-3.};
    ray=line::blockRay(p,true,query);
    assert(ray && calls==2 && ray->includeFluids && ray->from.y==63.625);
    assert(sampled.x==-4. && sampled.y==60.5 && sampled.z==9.);
    p.vehicle.reset();
    ray=line::blockRay(p,true,query);
    assert(ray && calls==2 && ray->from.x==12. && ray->from.y==65. && ray->from.z==-4.);
    p.shipOffset.reset();
    assert(!line::blockRay(p,true,[](auto){return line::Result{};}));
    p.reach=-1.;
    assert(!line::blockRay(p,true,query) && calls==2);
    p.reach=1.;
    p.view.y=NAN;
    assert(!line::blockRay(p,true,query) && calls==2);
}
}
int main() {
    physics_pro::enableBoats();
    auto const* api=fABsPhysicsPro_GetWaveApi(FPP_WAVE_ABI_V1);
    assert(api);
    rangeAndFog();
    waves(api);
    motion();
    picking();
    physics_pro::disableBoats();
    std::puts("PASS waterline: gates, fog, raw vs warped wave, heave, mount and block picking");
}
