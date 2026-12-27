#include "OceanClassic.h"
#include "BoatRegistry.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::classic;
static bool near(double a,double b,double tol=1e-5){return std::abs(a-b)<=tol;}
int main() {
    static_assert(sizeof(FppWaveStateV1)==32 && sizeof(FppWaveSampleV1)==72);
    physics_pro::enableBoats();
    auto const* api=fABsPhysicsPro_GetWaveApi(1);
    assert(api && !fABsPhysicsPro_GetWaveApi(2));
    auto s=initialState;
    FppWaveStateV1 cpu{};
    assert(api->initialize(&cpu));
    assert(valid({}));
    assert(pixelBands(0.f)==13 && pixelBands(0.5f)==30 && pixelBands(1.f)==48);
    assert(vertexWeight(32)==0.9375f && vertexWeight(2)==0 && vertexWeight(27,32,true)==-1);
    assert(near(cornerY(8.f/9,8.f/9,8.f/9,8.f/9),stillVertexY));
    assert(near(cornerY(8.f/9,0,0,1),80./108.-0.001));
    assert(near(cornerY(8.f/9,1,0,0),0.999));
    assert(near(cornerY(8.f/9,-1,0,0),80./99.-0.001));
    assert(distanceBlend(50,100)==1 && near(distanceBlend(70,100),0.5) && distanceBlend(91,100)==0);
    assert(distanceBlend(1000,0)==1 && rippleMask(-0.2f,0)==0 && rippleMask(0.4f,0.3f)==1);
    assert(rippleStep(32,512)==0.125f && rippleStep(64,128)==0.25f);
    double peakError=0;
    for(int tick=0;tick<480;++tick) {
        float const rain=tick>=120 && tick<360?1.f:0.f, thunder=tick>=240 && tick<360?1.f:0.f;
        assert(advance(s,0.05,rain,thunder) && api->advance(&cpu,0.05,rain,thunder));
        assert(cpu.ocean_time==s.ocean_time && cpu.height_factor==s.height_factor && cpu.speed_factor==s.speed_factor);
        for(int i=-8;i<=8;++i) {
            FppWavePointV1 p{1000000.+i,62.,-999999.75,1000000,-1000000,62,vertexWeight(32)};
            FppWaveSampleV1 a{};
            assert(api->sample(&cpu,&p,&a));
            auto const v=sample(s,p.x,p.z,p.anchor_x,p.anchor_z,p.weight);
            auto const local=sample(s,i,0.25,0,0,p.weight);
            assert(v.dx==0 && v.dz==0 && v.dy==local.dy && v.nx==local.nx && v.nz==local.nz);
            assert(near(v.nx*v.nx+v.ny*v.ny+v.nz*v.nz,1));
            assert(v.dy==vertexHeight(s,i,0.25,0,0,p.weight));
            auto const low=sample(s,i,0.25,0,0,p.weight,1.f,0.f,0.f);
            assert(low.dy==local.dy && low.dy==low.pixelHeight);
            peakError=std::max(peakError,std::abs(a.height-v.dy));
        }
    }
    assert(peakError<0.0001);
    auto const flat=sample(s,4.,-1.,0,0,1,0);
    assert(flat.dy==0 && flat.ny==1 && flat.pixelHeight==0);
    auto const moving=sample(s,4.,-1.,0,0,1,1,1);
    assert(near(moving.dy-vertexHeight(s,4.,-1.,0,0,1),0.01));
    assert(vertexHeight(s,1.,0.,0,0,-1,1,20)==0);
    assert(vertexHeight(s,1.,0.,0,0,0,1,20)>0);
    assert(vertexHeight(s,1.,0.,INT32_MAX,0,1)==0);
    assert(vertexHeight(s,NAN,0.,0,0,1)==0);
    Settings config;
    config.oceanWeatherClear=0.5f;
    config.oceanWeatherRain=1.f;
    config.oceanWeatherThunder=0.25f;
    config.oceanHorizontalWaveScale=0.25f;
    config.oceanWaveHeightMultiplier=2.f;
    config.oceanBaseSpeed=0.f;
    s=initialState;
    for(int k=0;k<200;++k) assert(advance(s,0.05,1.f,1.f,config));
    assert(near(s.height_factor,1.4) && near(s.speed_factor,1.25) && s.ocean_time==0.);
    assert(s.horizontal_scale==0.25f && s.height_multiplier==2.f);
    config.oceanHorizontalWaveScale=0.f;
    assert(!valid(config) && !advance(s,1.,1.f,1.f,config));
    assert(!advance(s,-1.,0,0) && !advance(s,NAN,0,0) && !advance(s,1.,0,INFINITY));
    assert(s.ocean_time==0.);
    s=initialState;
    assert(advance(s,1.,0,0) && near(s.ocean_time,1.-0.1*(1.-std::exp(-1.))));
    physics_pro::disableBoats();
    std::printf("480 clock steps and 8160 CPU/vertex comparisons passed. Maximum height deviation %.9g blocks.\n",peakError);
}
