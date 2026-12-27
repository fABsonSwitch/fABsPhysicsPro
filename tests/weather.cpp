#include "WeatherModel.h"
#include <cassert>
#include <limits>
#include <iostream>

using namespace physics_pro;
int main() {
    auto close = [](double a, double b){ return std::abs(a-b) < 1e-6; };
    WeatherConfig c;
    assert(validWeather(c));
    assert(close(windStrength(c,0,0),0.1));
    assert(close(windStrength(c,1,0),0.4333));
    assert(close(windStrength(c,1,1),0.89992));
    assert(precipitationDensity(c,0,1)==0);
    assert(precipitationDensity(c,0.199f,0)==0);
    assert(precipitationDensity(c,0.2f,0)==1);
    assert(precipitationDensity(c,1,0.499f)==5);
    assert(precipitationDensity(c,1,0.5f)==6);
    assert(precipitationDensity(c,1,1)==7);
    assert(!precipitationDensity(c,NAN,1) && !precipitationDensity(c,1,NAN));
    c.windPhysics=false;
    assert(windStrength(c,1,1)==0);
    c.weatherParticles=false;
    assert(!precipitationDensity(c,1,1));
    c.weatherRainStrength=std::numeric_limits<float>::infinity();
    assert(!validWeather(c));
    c={}; c.weatherThunderParticleAmount=-1;
    assert(!validWeather(c));
    c={}; c.extraParticlesPerTick=129;
    assert(!validWeather(c));
    assert(climate(true,false,false)==Precipitation::Dust);
    assert(climate(false,false,false)==Precipitation::None);
    assert(climate(false,true,false)==Precipitation::Snow);
    assert(climate(false,true,true)==Precipitation::Rain);
    assert(exposedVolume(0,64,0,[](int,int){return 70;})==0);
    assert(exposedVolume(0,64,0,[](int,int){return 50;})==1356);
    assert(exposedVolume(-300,64,15,[](int x,int z){return (x==-306 && z==15) ? 64 : 70;})==6);
    WeatherHeights heights{20,-4};
    int probes=0;
    auto top=[&](int x,int z) {++probes;return x==21 && z==-3 ? 75 : 65;};
    assert(heights.above({20,72,-4},{20.8,71,-3.5},top));
    assert(!heights.above({20,72,-4},{21,71,-3},top) && probes==4);
    assert(!heights.above({20,72,-4},{21,71,-3},top) && probes==4);
    assert(!heights.above({20,66,-4},{20,65,-4},top));
    assert(!heights.above({20,72,-4},{23,71,-3},top));
    WeatherBudget budget;
    assert(budget.take(1356,7,12)==12);
    assert(budget.take(0,7,12)==0 && !budget.remainder);
    int total=0;
    for(int i=0;i<200;++i) total+=budget.take(1,7,12);
    assert(total==7 && !budget.remainder);
    for(int density=1;density<=7;++density) {
        int count=0;
        for(int i=0;i<1400;++i) {
            int const n=budget.take(1356,density,12);
            assert(n>=0 && n<=12);
            count+=n;
        }
        assert(count==2400*density && budget.remainder==0);
    }
    assert(budget.take(INT_MAX,INT_MAX,INT_MAX)==128);
    assert(budget.take(1356,0,12)==0 && !budget.remainder);
    assert(WeatherBudget::liveTarget(1,5,512)==5);
    assert(WeatherBudget::liveTarget(1356,7,512)==512);
    assert(WeatherBudget::liveTarget(1356,5,512)==365);
    assert(WeatherBudget::liveTarget(1356,7,0)==0);
    assert(WeatherBudget::liveTarget(INT_MAX,INT_MAX,512)==512);
    auto half=[](){return 0.5f;};
    Vector const wind{0.5,0.25,-0.5};
    auto const rain=launchWeather(Precipitation::Rain,wind,0.5f,half);
    auto const snow=launchWeather(Precipitation::Snow,wind,0.5f,half);
    auto const dust=launchWeather(Precipitation::Dust,wind,0.5f,half);
    assert(rain.x==0.25 && rain.z==-0.25 && rain.y==-0.6);
    assert(snow.x==0.25 && snow.z==-0.25 && snow.y==-0.05);
    assert(dust.x==0.5 && dust.z==-0.5 && dust.y==-0.05);
    WindNoise n{0};
    assert(std::abs(n.noise(-0.75,2.25)-0.04640007019042969)<1e-9);
    assert(std::abs(n.noise(18.95,-4.3,3.2)+0.16593323104723526)<1e-9);
    assert(std::abs(n.noise(-41.133,287.8,0.25)+0.015708212382713704)<1e-9);
    assert(n.noise(NAN,1)==0 && n.noise(0,INFINITY,0)==0);
    WindField const a{windSeed("overworld")}, b{windSeed("overworld")};
    for (int i=-2048;i<2048;++i) {
        double const x=i*0.03125;
        assert(n.noise(x,0.25)==n.noise(x-256.,0.25));
        auto v=a.direction(i,64,i+2048), repeat=b.direction(i,64,i+2048);
        assert(v.x==repeat.x && v.y==repeat.y && v.z==repeat.z);
        assert(std::hypot(v.x,v.z)<=1.000001 && v.y>=0 && v.y<=1);
    }
    std::cout<<"Weather, climate, shelter, launch and 4096 wind samples passed\n";
}
