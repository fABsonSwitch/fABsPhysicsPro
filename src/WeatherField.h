#pragma once
#include "WeatherModel.h"
#include <array>
#include <cstddef>

namespace physics_pro {
// Raw lightning is Java's independent thunder ramp. Level.getThunderLevel
// already contains rain when the input comes from a Java-compatible getter.
enum class ThunderInput { Raw, RainWeighted };
struct WeatherField {
    float rain, thunder;
    float strength;        // particles and ambient wind
    float physicalStrength; // smoke, cloth, non-kinematic debris
    int density;
};

inline std::optional<WeatherField> weatherField(WeatherConfig config, float rain, float thunder,
                                               ThunderInput input) {
    if(!validWeather(config) || !(rain>=0.f && rain<=1.f && thunder>=0.f && thunder<=1.f)) return {};
    if(input==ThunderInput::Raw) thunder*=rain;
    else if(input!=ThunderInput::RainWeighted || thunder>rain) return {};
    bool const physical=config.windPhysics;
    config.windPhysics=true; // getWindStrengthFast does not consult the body toggle
    float const strength=windStrength(config,rain,thunder);
    return WeatherField{rain,thunder,strength,physical ? strength : 0.f,
                        precipitationDensity(config,rain,thunder)};
}

struct WindBlock {
    bool air=false, leaves=false, fullCollision=false, sturdyDown=false, sturdyUp=false;
    constexpr bool blocks() const {
        return !air && !leaves && (fullCollision || sturdyDown || sturdyUp);
    }
};

// The motion height may be one above the last buildable cell.
// Missing columns/cells must return std::nullopt from the supplied readers.
struct WindColumn {
    int minY, maxYExclusive, motionHeight;
};

template<class Cell>
std::optional<int> windBarrier(WindColumn column,int x,int z,Cell&& cell) {
    auto const [bottom,end,top]=column;
    if(bottom>=end || top<bottom || top>end || int64_t(top)-bottom>4096) return {};
    for(int y=std::min(top,end-1);;--y) {
        std::optional<WindBlock> const block=cell(x,y,z);
        if(!block) return {};
        if(block->blocks() || y==bottom) return y;
    }
}

// Single world thread. Direct mapping bounds storage without allocating on a miss.
// Use persistent=true only with reliable change and chunk unload notifications.
template<size_t Capacity=2048>
class WindShelter {
    static_assert(Capacity>0);
    struct Entry { int x,z,height; bool known; };
    std::array<Entry,Capacity> columns{};
    uintptr_t world=0;
    uint64_t tick=0;
    unsigned updates=0;
    Entry& slot(int x,int z) {
        auto const hash=(uint32_t(x)*0x9e3779b1u) ^ (uint32_t(z)*0x85ebca77u);
        return columns[(hash^(hash>>16))%Capacity];
    }
public:
    void clear() {
        for(auto& e:columns) e.known=false;
        updates=0;
    }

    void begin(uintptr_t id,uint64_t time,int cameraX,int cameraZ,bool persistent=false) {
        if(!persistent || !id || id!=world || time<tick) clear();
        world=id;
        tick=time;
        if(++updates==8) {
            updates=0;
            for(auto& e:columns) if(e.known) {
                double const dx=double(e.x)-cameraX, dz=double(e.z)-cameraZ;
                if(dx*dx+dz*dz>16900.) e.known=false;
            }
        }
    }

    void blockUpdate(int x,int y,int z) {
        auto& e=slot(x,z);
        if(e.known && e.x==x && e.z==z && y>=e.height) e.known=false;
    }

    template<class Column,class Cell>
    std::optional<int> height(int x,int z,Column&& column,Cell&& cell) {
        if(!world) return {};
        auto& e=slot(x,z);
        if(e.known && e.x==x && e.z==z) return e.height;
        std::optional<WindColumn> const bounds=column(x,z);
        if(!bounds) return {};
        auto const h=windBarrier(*bounds,x,z,cell);
        if(h) e={x,z,*h,true};
        return h;
    }

    template<class Column,class Cell>
    float strength(WeatherField const& weather,int x,int y,int z,Column&& column,Cell&& cell) {
        if(!(weather.physicalStrength>0.f)) return 0.f;
        auto const h=height(x,z,column,cell);
        return h && y>=*h ? weather.physicalStrength : 0.f;
    }
};

// One velocity change for a smoke update or a dynamic, unfrozen rigid body.
// Pass the local, sheltered strength. This is not an acceleration or a new speed.
inline Vector windVelocityDelta(Vector field,float strength) {
    if(!(strength>0.001f) || !std::isfinite(strength)) return {};
    float const scale=strength*0.35f;
    Vector const delta{float(field.x)*scale,float(field.y)*scale*0.2f,float(field.z)*scale};
    if(!std::isfinite(delta.x) || !std::isfinite(delta.y) || !std::isfinite(delta.z)) return {};
    return delta;
}
}
