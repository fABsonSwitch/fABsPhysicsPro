#include "WindDomain.h"
#include "BoatRegistry.h"
#include <cassert>
#include <iostream>
using namespace physics_pro;
int main() {
    auto close=[](float a,float b){return std::abs(a-b)<1.e-5f;};
    assert(windExposure(0,60,0,[](int,int){return 60;})==1.f);
    assert(windExposure(0,60,0,[](int,int){return 66;})==0.f);
    int reads=0;
    auto opening=windExposure(-8,60,-8,[&](int x,int z){
        ++reads;
        return x==-5 && z==-4?59:90;
    });
    assert(close(opening,1.f/6.f) && reads<=113);
    assert(close(windExposure(-2,60,7,[](int x,int z){return x==1 && z==7?64:99;}),1.f/6.f));
    WeatherColumns columns{-6,4};
    int calls=0;
    auto top=[&](int x,int z){
        return columns.get(x,z,[&](int j,int)->std::optional<int>{
            ++calls;
            if(j==-6) return {};
            return 65;
        }).value_or(66);
    };
    auto const exposure=windExposure(-6,60,4,top);
    auto const volume=exposedVolume(-6,60,4,top);
    assert(calls==113 && exposure>0.f && volume==100);
    assert(top(-6,4)==66 && top(-5,4)==65 && top(12,4)==66 && calls==113);
    WeatherColumns nextTick{-6,4};
    assert(nextTick.get(-6,4,[](int,int){return 60;})==60);
    WindEnvelope clear;
    clear.step(1.f,{0.6f,0,0,0,0.1f});
    assert(close(clear.volume,0.004f) && clear.pitch==1.f);
    WindEnvelope storm;
    storm.step(1.f,{0.8f,0,0,0,0.9f});
    assert(close(storm.volume,0.05f) && close(storm.pitch,1.03f));
    for(int i=0;i<300;++i) storm.step(0.f,{0.8f,0,0,0,0.9f});
    assert(close(storm.volume,0.f) && close(storm.pitch,1.4f));
    WindDomain cache;
    cache.begin(1,10);
    auto old=cache.direction(17,43,96);
    for(int i=11;i<17;++i) {
        cache.begin(1,i);
        assert(cache.direction(17,43,96).x==old.x);
    }
    cache.begin(1,17);
    assert(cache.direction(17,43,96).x!=old.x);
    cache.begin(2,10);
    assert(cache.direction(17,43,96).x==old.x);
    assert(overworldWind().heading({1,0,0},0)==0);
    assert(overworldWind().heading({0,0,-1},0)==270);
    assert(!fABsPhysicsPro_GetWindApi(1));
    enableBoats();
    auto* api=fABsPhysicsPro_GetWindApi(1);
    assert(api && api->version==1 && api->size==sizeof(*api) && !fABsPhysicsPro_GetWindApi(2));
    FppWindQueryV1 q{12,-321,64,0.5f,1.f,1.f,0};
    FppWindSampleV1 sample{};
    assert(api->sample(&q,&sample) && close(sample.strength,0.89992f));
    assert(sample.heading_degrees>=0 && sample.heading_degrees<360);
    auto v=overworldWind().direction(-321,64,12,0.5f);
    assert(sample.x==float(v.x) && sample.z==float(v.z));
    q.partial_tick=1.f;
    assert(api->sample(&q,&sample));
    auto next=overworldWind().direction(-321,64,13);
    assert(sample.x==float(next.x) && sample.z==float(next.z));
    q.thunder=NAN;
    assert(!api->sample(&q,&sample) && sample.x==float(next.x));
    assert(!api->sample(nullptr,&sample) && !api->sample(&q,nullptr));
#ifdef LL_PLAT_C
    FppCameraWindV1 out{};
    assert(api->camera && !api->camera(&out));
    publishWind(cache.camera(17,43,96,0.5f,0.75f));
    assert(api->camera(&out) && out.tick==10 && out.exposure==0.5f && close(out.volume,0.0208333f));
    clearWind();
    assert(!api->camera(&out));
#else
    assert(!api->camera);
#endif
    disableBoats();
    assert(!fABsPhysicsPro_GetWindApi(1));
    std::cout<<"Wind clock, cache, roof opening, envelope and API tests passed\n";
}
