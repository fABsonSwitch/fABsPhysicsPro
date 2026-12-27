#include "WeatherField.h"
#include "WindDomain.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro;

int main() {
    auto close=[](double a,double b){return std::abs(a-b)<1e-6;};
    WeatherConfig config{};
    float previous=0;
    int transitions=0;
    for(int phase=0;phase<4;++phase) for(int n=0;n<=100;++n) {
        float const p=float(n)/100.f;
        float const rain=phase==0 ? p : phase==3 ? 1.f-p : 1.f;
        float const raw=phase==0 ? 0.f : phase==1 ? p : phase==2 ? 1.f-p : 1.f;
        auto const f=weatherField(config,rain,raw,ThunderInput::Raw);
        auto const weighted=weatherField(config,rain,rain*raw,ThunderInput::RainWeighted);
        assert(f && weighted && f->thunder==weighted->thunder && f->rain==rain);
        assert(f->strength==weighted->strength && f->physicalStrength==f->strength);
        assert(close(f->strength,0.1f+0.3333f*(rain+1.4f*(raw*rain))));
        assert(f->density==int(rain*5.f)+int((raw*rain)*2.f));
        if(n>0) assert(phase<2 ? f->strength>=previous : f->strength<=previous);
        previous=f->strength;
        ++transitions;
    }
    auto const storm=*weatherField(config,1,1,ThunderInput::Raw);
    auto const clearing=*weatherField(config,0.5f,1,ThunderInput::Raw);
    assert(clearing.density==3 && close(clearing.strength,0.49996));
    assert(close(storm.strength,0.89992) && storm.density==7);
    config.windPhysics=false;
    auto const visual=*weatherField(config,1,1,ThunderInput::Raw);
    assert(visual.physicalStrength==0 && visual.strength==storm.strength && visual.density==7);
    config.weatherParticles=false;
    assert(weatherField(config,1,1,ThunderInput::Raw)->density==0);
    assert(!weatherField(config,NAN,1,ThunderInput::Raw));
    assert(!weatherField(config,0.5f,1,ThunderInput::RainWeighted));
    assert(!weatherField(config,1,-1,ThunderInput::Raw));
    config.weatherClearStrength=std::numeric_limits<float>::infinity();
    assert(!weatherField(config,1,1,ThunderInput::Raw));

    constexpr WindBlock leaves{false,true,true,true,true};
    constexpr WindBlock empty{true,false,true,true,true};
    constexpr WindBlock cube{false,false,true};
    constexpr WindBlock slab{false,false,false,true};
    constexpr WindBlock upper{false,false,false,false,true};
    static_assert(!leaves.blocks() && !empty.blocks() && !WindBlock{}.blocks());
    static_assert(cube.blocks() && slab.blocks() && upper.blocks());
    int columns=0,cells=0;
    bool roof=false,missing=false;
    auto bounds=[&](int,int)->std::optional<WindColumn>{
        ++columns;
        if(missing) return {};
        return WindColumn{-64,320,74};
    };
    auto read=[&](int,int y,int)->std::optional<WindBlock>{
        ++cells;
        if(y==73) return leaves;
        if(roof && y==70) return upper;
        if(y==62) return cube;
        return empty;
    };
    WindShelter<1> cache;
    auto at=[&](int y){return cache.strength(storm,-2,y,-4,bounds,read);};
    assert(at(72)==0 && columns==0);
    cache.begin(1,100,-2,-4,true);
    assert(at(61)==0 && at(62)==storm.strength && at(65)==storm.strength);
    assert(columns==1 && cells==13);
    assert(windExposure(-2,65,-4,[](int,int){return 74;})==0.f);
    assert(cache.strength(visual,-2,65,-4,bounds,read)==0);
    cache.blockUpdate(-2,61,-4);
    cache.blockUpdate(4,72,-4);
    assert(at(64)>0 && columns==1);
    roof=true;
    cache.blockUpdate(-2,70,-4);
    assert(at(64)==0 && at(70)>0 && columns==2);
    roof=false;
    cache.blockUpdate(-2,70,-4);
    assert(at(65)>0 && columns==3);
    for(int n=1;n<=7;++n) cache.begin(1,100+n,128,-4,true);
    assert(at(65)>0 && columns==3); // 130 blocks exactly
    for(int n=8;n<=15;++n) cache.begin(1,100+n,129,-4,true);
    assert(at(65)>0 && columns==4);
    cache.begin(2,116,-2,-4,true);
    assert(at(65)>0 && columns==5);
    cache.begin(2,99,-2,-4,true);
    assert(at(65)>0 && columns==6);
    assert(cache.height(6,7,bounds,read)==62 && at(65)>0 && columns==8);
    cache.begin(2,100,-2,-4);
    missing=true;
    assert(at(65)==0);
    missing=false;
    assert(at(65)>0 && columns==10);
    assert(!windBarrier({-64,320,321},1,2,read));
    assert(!windBarrier({-64,320,100},1,2,[](int,int,int){return std::nullopt;}));
    assert(windBarrier({-2,3,3},1,2,[](int,int y,int){assert(y<3);return WindBlock{};})==-2);
    assert(windBarrier({INT_MIN,INT_MIN+1,INT_MIN},1,2,read)==INT_MIN);

    Vector const delta=windVelocityDelta({0.5,1,-1},storm.strength);
    assert(close(delta.x,0.157486) && close(delta.y,0.0629944) && close(delta.z,-0.314972));
    assert(windVelocityDelta({1,1,1},0.001f).x==0 && windVelocityDelta({1,NAN,1},1).z==0);
    auto const low=overworldWind().direction(-2,65,100);
    auto const high=overworldWind().direction(-2,165,100);
    auto const later=overworldWind().direction(-2,65,102);
    assert(low.x!=high.x && low.x!=later.x);
    assert(windVelocityDelta(low,at(61)).x==0 && windVelocityDelta(high,at(165)).x!=0);
    std::cout<<transitions<<" weather ramp samples, terrain, cache boundaries and velocity checks passed\n";
}
