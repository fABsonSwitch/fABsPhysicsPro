#include "BoatWater.h"
#include "BoatRegistry.h"
#include "OceanPackets.h"
#include <bit>
#include <iostream>
#include <string_view>
using namespace physics_pro;
namespace {
int failures=0;
void check(bool ok,char const* what) {if(!ok) {++failures;std::cout<<"FAIL "<<what<<'\n';}}
ExportedOcean pack(uint32_t side) {
    ExportedOcean p;p.tickClock=true;p.fftSide=side;p.heading=122.f;return p;
}
void levels(int i,float& rain,float& thunder) {
    rain=i<80?0.f:std::min(1.f,(i-80)/60.f);
    thunder=i<200?0.f:std::min(1.f,(i-200)/40.f);
}
// Identical in the current and patched builds when nothing opts in.
uint64_t trace(ExportedOcean const& p) {
    BoatWater sea;uint64_t hash=14695981039346656037ull;
    auto add=[&](auto n){hash=(hash^uint64_t(n))*1099511628211ull;};
    for(int i=0;i<400;++i) {
        float r,t;levels(i,r,t);
        sea.begin(7,fABsPhysicsPro_GetWaveApi(1),r,t,p,23900+i);
        auto const& s=sea.waveState();
        for(float f:{s.base_speed,s.height_multiplier,s.horizontal_scale,s.height_factor,s.speed_factor})
            add(std::bit_cast<uint32_t>(f));
        add(std::bit_cast<uint64_t>(s.ocean_time));
        add(std::bit_cast<uint64_t>(sea.simulationTime()));
        add(std::bit_cast<uint32_t>(sea.spectrum().settings.displacement));
        add(std::bit_cast<uint32_t>(sea.spectrum().settings.area));
    }
    return hash;
}
}
int main() {
    enableBoats();
    check(fABsPhysicsPro_GetWaveApi(1)!=nullptr,"wave API available");
    // Without this the comparison below could pass on an idle simulation.
    check(trace(pack(0))!=trace(pack(64)),"FFT time is running");
    std::cout<<"trace "<<trace(pack(0))<<' '<<trace(pack(64))<<'\n';
    auto ignored=pack(64);ignored.waves={2.f,3.f,.5f,1.f,1.f,1.f};
    check(trace(ignored)==trace(pack(64)),"values without opt-in are ignored");
    auto classic=pack(0);classic.controls=true;classic.waves=ignored.waves;
    check(trace(classic)==trace(pack(0)),"Classic packs ignore the controls");
    auto neutral=pack(64);neutral.controls=true;
    check(trace(neutral)==trace(pack(64)),"opted-in defaults match older packs");

    for(float speed:{0.f,1.f,3.f}) for(float height:{0.f,1.f,2.f}) {
        ocean_packets::Controls wanted;
        wanted.speed=speed;wanted.height=height;wanted.scale=.337f;
        wanted.clear=.111f;wanted.rain=1.25f;wanted.thunder=.5f;
        auto const s=*ocean_packets::snapped(wanted);
        auto p=pack(64);p.controls=true;
        p.waves={s.height,s.speed,s.scale,s.clear,s.rain,s.thunder};
        BoatWater sea;fft::Clock expected;expected.seconds=100*0.0385;
        float heightFactor=.7f+.4f*s.clear;
        bool same=true,state=true;
        for(int i=0;i<400;++i) {
            float r,t;levels(i,r,t);
            sea.begin(7,fABsPhysicsPro_GetWaveApi(1),r,t,p,100+i);
            float const weather=s.clear+s.rain*r+s.thunder*t;
            if(i) {
                expected.advance(.05,weather,s.speed);
                heightFactor+=(.7f+.4f*weather-heightFactor)*float(1.-std::exp(-.2));
            }
            same&=sea.simulationTime()==expected.seconds;
            auto const& w=sea.waveState();
            state&=w.height_multiplier==s.height && w.base_speed==s.speed && w.horizontal_scale==s.scale &&
                   std::abs(w.height_factor-heightFactor)<1e-4f;
            state&=sea.spectrum().settings.displacement==s.height && sea.spectrum().settings.area==s.scale;
        }
        check(same,"wave time follows the snapped speed and weather");
        check(state,"height, scale and layer amplitude follow the snapped values");
        auto changed=p;changed.waves.height=.5f;changed.waves.speed=.5f;
        sea.begin(7,fABsPhysicsPro_GetWaveApi(1),1,1,changed,500);
        check(sea.waveState().height_multiplier==s.height && sea.waveState().base_speed==s.speed,"no live update");
    }
    // The CPU surface scales with height and area exactly like the shader expression.
    auto grid=[](float height,float scale,double x) {
        fft::Settings f;f.resolution=64;f.displacement=height;f.area=scale;
        fft::Ocean o(f);o.update(3.f,false);
        return o.vertex(float(x*scale),0.f,1.f,1.f,0.f);
    };
    auto const one=grid(1.f,1.f,12.),two=grid(2.f,1.f,12.),half=grid(1.f,.5f,12.);
    check(std::abs(two.y-2*one.y)<1e-5 && std::abs(half.y-.5*one.y)<1e-5 && std::abs(one.y)>1e-4,"grid scaling");
    std::cout<<"Routing checks finished, failures "<<failures<<'\n';
    return failures!=0;
}
