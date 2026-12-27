#pragma once
#include "SurfaceApi.h"
#include "WeatherModel.h"

namespace physics_pro {

// The biome and permission are sampled at camera Y in the candidate XZ column.
// Java then evaluates temperature on that biome at the lower end of the spawn range.
template<class WarmEnough>
Precipitation precipitationAt(bool desert,bool permits,int spawnY,int motionHeight,WarmEnough&& warmEnough) {
    if(spawnY<motionHeight || (!desert && !permits)) return Precipitation::None;
    if(desert) return Precipitation::Dust;
    int const base=int(std::max(int64_t(spawnY)-14,int64_t(motionHeight)));
    return climate(false,true,warmEnough(base));
}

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
