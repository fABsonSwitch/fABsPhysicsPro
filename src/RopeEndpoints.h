#pragma once
#include "BlockDebrisMesh.h"
#include <numbers>
#include <optional>

namespace physics_pro::rope {
using Vec=debris::Vec;
using Box=debris::Bounds;
struct Endpoints {
    Vec start{},end{};
    bool valid() const {return start.sq()<1.e16 && end.sq()<1.e16;}
};
struct OceanOffsets {
    double originY{},targetY{};
    double relative() const {return originY-targetY;}
};
inline Endpoints leashEndpoints(Endpoints pins,OceanOffsets water={}) {
    pins.start.y+=water.originY;
    pins.end.y+=water.targetY;
    return pins;
}
inline std::optional<Endpoints> fishingEndpoints(Vec hand,Vec hookOld,Vec hook,double partial,OceanOffsets water={}) {
    if(!(partial>=0. && partial<=1.)) return {};
    auto p=hookOld+(hook-hookOld)*partial;
    p.y+=.25;
    auto ends=leashEndpoints({hand,p},water);
    if(!ends.valid()) return {};
    return ends;
}

// Supply a hand position directly when the native renderer exposes one.
// This recreates the 26.4 FishingHookRenderer hand calculation otherwise.
struct FishingView {
    Vec eye{}; // already interpolated
    float bodyYaw{},scale=1.f,swing{};
    bool rightMainArm=true,mainHandRod=true,crouching=false,firstPerson=false;
    Vec forward{0,0,1},left{1,0,0},up{0,1,0};
    float fovDegrees=70.f,nearDistance=.05f;
    double aspect=16./9.;
};
namespace detail {
inline float trig(double angle,bool cosine) {
    constexpr double units=10430.378350470453;
    auto const index=uint64_t(std::abs(angle)*units+.5+(cosine?16384.:0.))&65535;
    float const sample=float(std::sin(double(index)/units));
    return !cosine && angle<0.?-sample:sample;
}
} // namespace detail
inline std::optional<Vec> fishingHand(FishingView const& v) {
    if(!(v.eye.sq()<1.e16)) return {};
    double const side=v.rightMainArm==v.mainHandRod?1.:-1.;
    if(!v.firstPerson) {
        if(!(v.scale>0.f && v.scale<=128.f && std::abs(v.bodyYaw)<1.e7f)) return {};
        double const radians=v.bodyYaw*.017453292f;
        double const sinYaw=detail::trig(radians,false),cosYaw=detail::trig(radians,true);
        double const lateral=side*.35*v.scale,forward=.8*v.scale;
        return v.eye+Vec{-cosYaw*lateral-sinYaw*forward,(v.crouching?-.1875:0.)-.45*v.scale,
                         -sinYaw*lateral+cosYaw*forward};
    }
    if(!(v.fovDegrees>0.f && v.fovDegrees<179.f && v.aspect>0. && v.aspect<=32. &&
         v.nearDistance>0.f && v.nearDistance<=1.f && v.swing>=0.f && v.swing<=1.f)) return {};
    for(auto axis:{v.forward,v.left,v.up}) if(!(std::abs(axis.sq()-1.)<.001)) return {};
    if(std::abs(v.forward.dot(v.left))>.001 || std::abs(v.forward.dot(v.up))>.001 ||
       std::abs(v.up.dot(v.left))>.001) return {};
    double const halfHeight=std::tan(double(v.fovDegrees*.017453292f)*.5)*v.nearDistance;
    auto p=(v.forward*v.nearDistance+v.up*(halfHeight*-.1f)-v.left*(halfHeight*v.aspect*(.525f*side)))
           *(960./v.fovDegrees);
    float const swing=detail::trig(std::sqrt(v.swing)*std::numbers::pi_v<float>,false);
    float const yaw=swing*.5f,pitch=-swing*.7f;
    double const sy=detail::trig(yaw,false),cy=detail::trig(yaw,true);
    double const sx=detail::trig(pitch,false),cx=detail::trig(pitch,true);
    auto const z=p.z*cy-p.x*sy;
    return v.eye+Vec{p.x*cy+p.z*sy,p.y*cx+z*sx,z*cx-p.y*sx};
}
} // namespace physics_pro::rope
