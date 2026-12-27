#pragma once
#include "BlockDebris.h"
#include "WaterEntry.h"
#include "SurfaceApi.h"

namespace physics_pro::debris {

// The PhysX mesh is centered and uses its **unrotated visual** positions.
// Rotating an AABB or querying the collision hull changes the result.
inline float waterRadius(Body const& body) {
    if(!body.shape || !body.size.valid()) return 0;
    auto const center=body.shape->box.center();
    float farthest=0;
    for(auto const& tri:body.shape->faces) {
        for(Vec p:{tri.a,tri.b,tri.c}) {
            auto r=p-center;
            float const x=float(r.x),y=float(r.y),z=float(r.z);
            farthest=std::max(farthest,x*x+y*y+z*z);
        }
    }
    return float(std::sqrt(double(farthest)))*float(std::max({body.size.x,body.size.y,body.size.z}));
}

struct WaterEntry {
    Vector position{};
    std::optional<FppRippleV1> ripple;
    physics_pro::Impact splash{}; // schedule Entry audio whenever count is positive
    bool spray{};                // only then pass to emitImpact(position,splash,.25,{},...)
};

// BasicRigidBody checks float Y speed and compares the promoted float
// bounding radius against a double .4. In particular, .4f passes this test.
inline WaterEntry waterEntry(Impact const& hit,float radius,bool ripples,bool particles) {
    WaterEntry out;
    float const speed=float(std::abs(hit.speed));
    if(!(ripples || particles) || !hit.position.valid() || !std::isfinite(speed) ||
       double(speed)<=4.52 || !(radius>0) || !std::isfinite(radius*2.f)) return out;
    out.position={hit.position.x,hit.position.y,hit.position.z};
    // radial(..., 1.f) passes the magnitude to OceanRippleImpulse, whose
    // constructor negates it. The surface API takes the signed result.
    if(ripples) out.ripple=FppRippleV1{hit.position.x,hit.position.y,hit.position.z,
        -1.f,std::max(.35f,radius*2.f),.28f,.42f,FPP_RADIAL,0};
    if(double(radius)<=.4) return out;
    const double amount=(double(radius)-.4)/(2.-.4);
    out.splash={int(std::clamp(30.+amount*45.,30.,75.)),
                std::clamp(.25+amount*(.7-.25),.25,.7),0.};
    out.spray=particles;
    return out;
}

// Invoke inside World::advance's callback, before retirement. The active
// array preserves creation order. No span or pointer escapes the callback.
inline WaterEntry waterEntry(Impact const& hit,std::span<Body const> bodies,bool ripples,bool particles) {
    if(!ripples && !particles) return {};
    auto const i=std::lower_bound(bodies.begin(),bodies.end(),hit.id,
        [](Body const& body,uint64_t id){return body.id<id;});
    if(i==bodies.end() || i->id!=hit.id || i->sleeping) return {};
    return waterEntry(hit,waterRadius(*i),ripples,particles);
}

}
