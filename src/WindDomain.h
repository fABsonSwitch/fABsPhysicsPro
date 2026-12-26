#pragma once
#include "WindApi.h"
#include "WeatherModel.h"
#include <array>
#include <map>

namespace physics_pro {
inline WindField const& overworldWind() {
    static WindField const field(windSeed("overworld"));
    return field;
}
inline FppWindSampleV1 windSample(Vector direction, uint64_t tick, float strength, float partial=0.f) {
    return {float(direction.x),float(direction.y),float(direction.z),
            overworldWind().heading(direction,tick,partial),strength};
}

// Minimum 3D distance to exposed air within the horizontal six-block disk.
template<class Height>
float windExposure(int x,int y,int z,Height&& top) {
    double const center=double(top(x,z))-y;
    if(center<=0) return 1.f;
    double nearest=std::min(36.,center*center);
    for(int i=-6;i<=6;++i) for(int j=-6;j<=6;++j) {
        int const horizontal=i*i+j*j;
        if(!horizontal || horizontal>=nearest) continue;
        double const rise=std::max(0.,double(top(x+i,z+j))-y);
        nearest=std::min(nearest,horizontal+rise*rise);
    }
    return 1.f-float(std::sqrt(nearest))/6.f;
}

struct WindEnvelope {
    float volume=0.f,pitch=1.f;
    void step(float exposure,FppWindSampleV1 const& field) {
        float const length=std::sqrt(field.x*field.x+field.y*field.y+field.z*field.z);
        float const speed=std::isfinite(length)?length:0.f;
        float target=std::clamp(field.strength/0.9f,0.f,1.f);
        float const desiredPitch=target>0.3f ? std::clamp(1.f+std::max(0.f,speed-0.4f),0.5f,2.f) : 1.f;
        if(target<0.12f) target=std::clamp((speed-0.3f)/0.3f,0.f,1.f)*0.08f;
        target=std::clamp(target*exposure,0.f,1.f);
        volume+=(target-volume)*0.05f;
        pitch+=(desiredPitch-pitch)*0.075f;
    }
};

class WindDomain {
    uintptr_t dimension=0;
    int updates=0;
    uint64_t tick=0;
    WindEnvelope envelope{};
    std::map<std::array<int,3>,Vector> samples;
public:
    void begin(uintptr_t id, uint64_t time) {
        if(!id || id!=dimension || time<tick) {
            samples.clear();
            envelope={};
            dimension=id;
            updates=0;
        }
        tick=time;
        if(++updates>=8) {
            samples.clear();
            updates=0;
        }
    }
    Vector direction(int x,int y,int z) {
        auto const key=std::array{x,y,z};
        if(auto i=samples.find(key);i!=samples.end()) return i->second;
        auto const value=overworldWind().direction(x,y,tick);
        if(samples.size()<2048) samples.emplace(key,value);
        return value;
    }
    FppCameraWindV1 camera(int x,int y,int z,float exposure,float strength) {
        auto const field=windSample(direction(x,y,z),tick,strength);
        envelope.step(exposure,field);
        return {tick,field,exposure,envelope.volume,envelope.pitch};
    }
};
void publishWind(FppCameraWindV1 const& sample);
void clearWind();
}
