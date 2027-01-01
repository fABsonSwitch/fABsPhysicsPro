#pragma once
#include "SurfaceApi.h"
#include "WeatherModel.h"

namespace physics_pro {

inline int precipitationBase(int spawnY,int motionHeight) {
    return int(std::max(int64_t(spawnY)-14,int64_t(motionHeight)));
}

// The biome and permission are sampled at camera Y in the candidate XZ column.
// Java then evaluates temperature on that biome at the lower end of the spawn range.
template<class WarmEnough>
Precipitation precipitationAt(bool desert,bool permits,int spawnY,int motionHeight,WarmEnough&& warmEnough) {
    if(spawnY<motionHeight || (!desert && !permits)) return Precipitation::None;
    if(desert) return Precipitation::Dust;
    int const base=precipitationBase(spawnY,motionHeight);
    return climate(false,true,warmEnough(base));
}

// One spawn pass uses one camera Y and one world. Cache the climate decision,
// never a biome reference. Temperature changes with the lower sample height.
class SpawnClimate {
    struct Entry {
        int base{};
        std::optional<Precipitation> kind;
    };
    int cx,cz;
    std::array<Entry,29*29> cells{};
public:
    SpawnClimate(int x,int z):cx(x),cz(z){}
    template<class Read>
    Precipitation get(int x,int z,int spawnY,int motionHeight,Read&& read) {
        if(spawnY<motionHeight) return Precipitation::None;
        int const base=precipitationBase(spawnY,motionHeight);
        int64_t const i=int64_t(x)-cx+14,j=int64_t(z)-cz+14;
        bool reusable=true;
        if(i<0 || i>=29 || j<0 || j>=29) return read(reusable);
        auto& entry=cells[size_t(i+29*j)];
        if(entry.kind && entry.base==base) return *entry.kind;
        auto const kind=read(reusable);
        if(reusable) entry={base,kind};
        return kind;
    }
};

// Call once per surviving particle after incrementing age. Construction already
// moved it once at launch speed. The caller handles distance and collision.
inline void advancePrecipitation(FppPrecipitationV1& d,Vector& velocity) {
    d.previous_x=d.x;
    d.previous_y=d.y;
    d.previous_z=d.z;
    bool const rain=d.kind==FPP_RAIN;
    if(!rain) velocity.y-=0.002f;
    d.x+=velocity.x;
    d.y+=velocity.y;
    d.z+=velocity.z;
    if(!rain) {
        velocity.x*=0.999;
        velocity.y*=0.98;
        velocity.z*=0.999;
    }
}

struct PrecipitationBirth {
    FppPrecipitationV1 particle;
    Vector velocity;
    uint32_t lifetime;
};

struct WeatherSprite {
    float vx,vy,vz; // blocks per second
    float life,width,height,alpha,shade;
    int atlasU;
};

// A one-shot Bedrock emitter cannot be recalled through Level. Predict the
// source's radius cutoff for a stationary observer. Terrain expires it sooner.
inline WeatherSprite weatherSprite(PrecipitationBirth const& birth,Vector eye,float variant) {
    auto d=birth.particle;
    auto v=birth.velocity;
    uint32_t ticks=1;
    while(ticks<=birth.lifetime) {
        advancePrecipitation(d,v);
        float const x=float(d.x-eye.x),y=float(d.y-eye.y),z=float(d.z-eye.z);
        if(x*x+y*y+z*z>196.f) break;
        ++ticks;
    }
    auto const size=d.quad_size/16.f;
    WeatherSprite sprite{float(birth.velocity.x*20.),float(birth.velocity.y*20.),float(birth.velocity.z*20.),
        float(ticks)*0.05f,size*2,size*2,float(d.argb>>24)/255.f,float(d.argb&255u)/255.f,0};
    if(!(variant>=0.f && variant<1.f)) variant=0.f;
    if(d.kind==FPP_RAIN) {
        // Match visible dimensions and average coverage on a solid white quad.
        constexpr float lengths[]{15,7,5,9,10};
        constexpr float coverage[]{0.737f,0.226f,0.316f,0.243f,0.606f};
        int const index=int(variant*5.f);
        sprite.width=size*lengths[index];
        sprite.height=size;
        sprite.alpha*=coverage[index];
    } else if(d.kind==FPP_SNOW) {
        // Vanilla atlas row 11 has small centered white dots and crosses.
        constexpr int u[]{0,32,24,48};
        int const index=int(variant*4.f);
        sprite.atlasU=u[index];
        sprite.width=sprite.height=index==0 ? size*16.f : size*(index==2 ? 16.f : 9.6f);
    }
    return sprite;
}

struct WeatherRotation {
    float x=0,y=0,z=0,w=1;
};
struct PrecipitationPose {
    float x,y,z; // camera-relative
    WeatherRotation rotation;
    float quadSize;
    uint32_t argb;
};

namespace weather_detail {
inline WeatherRotation rainRotation(Vector delta,float rollUnit) {
    double const squared=delta.x*delta.x+delta.y*delta.y+delta.z*delta.z;
    double const k=squared>0 ? 1./std::sqrt(squared) : 0.;
    float const x=float(delta.x*k),y=squared>0 ? float(delta.y*k) : -1.f,z=float(delta.z*k);
    // Align the sprite's -X axis with its flight direction, then twist around X.
    WeatherRotation q{0,1,0,0};
    if(-x>=-0.999999f) {
        float const s=std::sqrt((1.f-x)*2.f);
        float const inv=1.f/s;
        float const b=z*inv,c=-y*inv,d=s*0.5f;
        float const norm=1.f/std::sqrt(b*b+c*c+d*d);
        q={0,b*norm,c*norm,d*norm};
    }
    float const halfAngle=rollUnit*5.f;
    float const sn=std::sin(halfAngle),cs=std::cos(halfAngle);
    return {q.w*sn,q.y*cs+q.z*sn,q.z*cs-q.y*sn,q.w*cs};
}
}

// rainRollUnit must be a constant [0,1) random sample retained for the life
// of the drop. Camera rotation is used only for snow and desert dust.
inline std::optional<PrecipitationPose> precipitationPose(FppPrecipitationV1 const& d,Vector eye,
        float partial,WeatherRotation camera,float rainRollUnit) {
    auto coordinate=[](double a){return std::abs(a)<=2147483648.;};
    if(!(partial>=0.f && partial<=1.f) || !(d.quad_size>0.f && std::isfinite(d.quad_size))
       || !coordinate(eye.x) || !coordinate(eye.y) || !coordinate(eye.z)
       || !coordinate(d.x) || !coordinate(d.y) || !coordinate(d.z)
       || !coordinate(d.previous_x) || !coordinate(d.previous_y) || !coordinate(d.previous_z)) return {};
    Vector const delta{d.x-d.previous_x,d.y-d.previous_y,d.z-d.previous_z};
    float const x=float((d.previous_x+delta.x*partial)-eye.x);
    float const y=float((d.previous_y+delta.y*partial)-eye.y);
    float const z=float((d.previous_z+delta.z*partial)-eye.z);
    WeatherRotation q=camera;
    if(d.kind==FPP_RAIN) {
        if(!(rainRollUnit>=0.f && rainRollUnit<1.f)) return {};
        q=weather_detail::rainRotation(delta,rainRollUnit);
        // Rotate local +Z and face the observer by reversing X and Z if needed.
        float const nx=2.f*(q.x*q.z+q.w*q.y);
        float const ny=2.f*(q.y*q.z-q.w*q.x);
        float const nz=1.f-2.f*(q.x*q.x+q.y*q.y);
        if(nx*x+ny*y+nz*z>=0.f) q={-q.z,q.w,q.x,-q.y};
    } else {
        if(d.kind!=FPP_SNOW && d.kind!=FPP_DUST) return {};
        float const len=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
        if(!(std::abs(len-1.f)<0.001f)) return {};
    }
    return PrecipitationPose{x,y,z,q,d.quad_size,d.argb};
}
}
