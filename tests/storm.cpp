#include "WeatherScene.h"
#include "RainImpacts.h"
#include "WeatherField.h"
#include "WindDomain.h"
#include <cassert>
#include <iostream>

using namespace physics_pro;

int main() {
    {
        SurfaceConfig defaults;
        RainImpacts burst(defaults.rainSplashesPerTick);
        int emitted=0;
        for(int i=0;i<9492;++i) emitted+=burst.take((i%16)-8.25,(i/16)%16-8.25);
        assert(emitted==10);
        RainImpacts fresh(2);
        assert(fresh.take(-.2,-.7) && !fresh.take(-.8,-.1));
        assert(fresh.take(.1,-.9) && !fresh.take(3,1));
        assert(!RainImpacts(0).take(0,0));
        defaults.rainSplashesPerTick=129;
        assert(!validSurface(defaults));
    }
    auto target=[](int x,int y,int z){return x==2 && y==62 && z==-2;};
    assert(crossesWater({1.5,64,-.9},{2.7,62.7,-1.2},target));
    assert(!crossesWater({2.,63.,-1.5},{2.,62.9,-1.5},target));
    assert(!crossesWater({2.,62.,-1.5},{2.,63.1,-1.5},target));
    assert(!crossesWater({2.,64.,-1.5},{2.,62.,0.5},target));
    assert(!crossesWater({2.,64.,-1.5},{2.,-100.,-1.5},target));
    assert(!crossesWater({2.,64.,-1.5},{2.,NAN,-1.5},target));
    // Isolate the precipitation gate from weather density and collision timing.
    auto rainTest=[](float amount,float pick,bool enabled,bool drops) {
        WeatherScene pool;
        pool.begin(1);
        SurfaceConfig settings;
        settings.oceanRipples=enabled;
        settings.oceanRainPuddleAmount=amount;
        settings.oceanRainDropParticles=drops;
        auto random=[pick](){return pick;};
        assert(pool.launch(Precipitation::Rain,{0,63.,0},{0,-1.,0},settings,random));
        bool splashed=false;
        pool.advance({0,64.,0},settings,true,
            [](Vector,Vector){return WeatherHit::Water;},random,[&](Vector){splashed=true;});
        assert(pool.liveCount()==0 && splashed==drops);
        return pool.ripples().size();
    };
    assert(rainTest(0.f,0.f,true,false)==0);
    assert(rainTest(.5f,.499f,true,false)==1);
    assert(rainTest(.5f,.5f,true,true)==0);
    assert(rainTest(1.f,.999f,true,true)==1);
    assert(rainTest(1.f,.25f,false,true)==0);
    WeatherScene scene;
    WindDomain wind;
    WeatherBudget budget;
    WeatherConfig config;
    SurfaceConfig surface;
    static FppSurfaceFrameV1 frame{};
    Vector const camera{-10.5,68.,-11.5};
    uint64_t time=0;
    int contacts=0, rainRipples=0;
    auto random=[](){return 0.25f;};
    auto water=[&](Vector,Vector to) {
        if(to.y>63.) return WeatherHit::None;
        ++contacts;
        return WeatherHit::Water;
    };
    int drops=0;
    auto splash=[&](Vector p){assert(p.y<=63.);++drops;};
    auto phase=[&](int ticks,float rain,float thunder,Precipitation type) {
        int emitted=0;
        for(int i=0;i<ticks;++i) {
            ++time;
            if(scene.begin(1)) budget={};
            wind.begin(1,time);
            auto const state=weatherField(config,rain,thunder,ThunderInput::Raw);
            assert(state);
            float const strength=state->strength;
            auto const cameraWind=wind.camera(-11,68,-12,1.f,strength);
            assert(cameraWind.tick==time && cameraWind.volume>=0 && cameraWind.volume<=1);
            scene.advance(camera,surface,true,water,random,splash);
            int const density=state->density;
            int const volume=exposedVolume(-11,68,-12,[](int,int){return 63;});
            int const limit=WeatherBudget::liveTarget(volume,density,FPP_MAX_WEATHER_V1);
            int const slots=budget.take(volume,density,config.extraParticlesPerTick);
            for(int j=0;j<slots && scene.liveCount()<limit;++j) {
                Vector const p{camera.x+j%4-2,70.,camera.z+j/4-1};
                auto const direction=wind.direction(int(std::floor(p.x)),70,int(std::floor(p.z)));
                auto const velocity=launchWeather(type,direction,strength,random);
                assert(scene.launch(type,p,velocity,surface,random));
                ++emitted;
            }
            scene.collect(frame);
            assert(frame.particle_count<=FPP_MAX_WEATHER_V1);
            for(uint32_t j=0;j<frame.particle_count;++j) {
                auto const& p=frame.particles[j];
                assert(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
                assert(p.y<=p.previous_y);
            }
            for(uint32_t j=0;j<frame.ripple_count;++j) {
                auto const& r=frame.ripples[j];
                assert(r.kind==FPP_RAIN_RIPPLE && r.y<=63.);
                ++rainRipples;
            }
        }
        return emitted;
    };
    assert(phase(20,0,0,Precipitation::None)==0 && scene.liveCount()==0);
    int const rain=phase(140,1,0,Precipitation::Rain);
    int const storm=phase(140,1,1,Precipitation::Rain);
    assert(rain==1200 && storm==1680);
    assert(scene.liveCount()>0 && contacts>0);
    assert(phase(1,0,0,Precipitation::None)==0 && scene.liveCount()>0);
    assert(phase(100,0,0,Precipitation::None)==0 && !scene.liveCount());
    assert(contacts==rainRipples && drops==contacts);
    int const rainDrops=drops;
    assert(phase(110,1,1,Precipitation::Snow)>0);
    assert(phase(500,0,0,Precipitation::None)==0 && !scene.liveCount());
    assert(phase(110,1,1,Precipitation::Dust)>0);
    assert(phase(500,0,0,Precipitation::None)==0 && !scene.liveCount());
    config.windPhysics=false;
    assert(drops==rainDrops);
    surface.oceanRainDropParticles=false;
    assert(phase(140,0.5f,1,Precipitation::Rain)==720);
    assert(phase(100,0,1,Precipitation::None)==0 && !scene.liveCount());
    assert(contacts==rainRipples && drops==rainDrops);
    std::cout<<time<<" synthetic weather ticks, "<<rain<<" rain launches, "<<storm
             <<" storm launches, "<<rainRipples<<" water contacts and clean decay passed\n";
}
