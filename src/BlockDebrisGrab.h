#pragma once
#include "BlockDebris.h"
#include <limits>

namespace physics_pro::debris::grab {
constexpr double reach=5.;
struct Drive {
    float stiffness=100.f,damping=20.f,forceLimit=2.f;
};
struct View {Vec eye,forward,up;};
struct Target {
    uint64_t id;
    Vec localAnchor,worldAnchor,handAnchor;
    Drive drive{};
};
struct Basis {
    Vec right,up,forward;
    Vec project(Vec v) const {return {v.dot(right),v.dot(up),v.dot(forward)};}
    Vec restore(Vec v) const {return right*v.x+up*v.y+forward*v.z;}
};
inline std::optional<Basis> basis(View view) {
    if(!view.eye.valid() || !view.forward.valid() || !view.up.valid()) return {};
    auto const f=view.forward.unit(),r=f.cross(view.up).unit();
    if(!(r.sq()>.99 && f.sq()>.99)) return {};
    return Basis{r,r.cross(f),f};
}
inline Vec inverse(Rotation const& q,Vec p) {return Rotation{q.v*(-1.),q.w}.apply(p);}

// Raycast against the actual convex collision triangles. Body::point() is
// a visual transform and can shrink while despawning, so it is not used here.
inline std::optional<double> hit(Body const& body,Vec eye,Vec unit) {
    if(!body.collision || !body.position.valid() || !(body.life>0) ||
       !body.size.valid() || !(body.size.x>0 && body.size.y>0 && body.size.z>0)) return {};
    auto const origin=inverse(body.rotation,eye-body.position);
    auto const ray=inverse(body.rotation,unit);
    auto const center=body.collision->box.center();
    Vec const half=body.collision->box.size().times(body.size)*.5;
    if(origin.sq()>(reach+std::sqrt(half.sq()))*(reach+std::sqrt(half.sq()))) return {};
    double nearest=std::numeric_limits<double>::infinity();
    bool inside=true;
    for(auto const& tri:body.collision->faces) {
        Vec const a=(tri.a-center).times(body.size);
        auto const e=(tri.b-tri.a).times(body.size),f=(tri.c-tri.a).times(body.size);
        auto const delta=origin-a;
        if(e.cross(f).dot(delta)>1.e-12) inside=false;
        auto const p=ray.cross(f);
        double const det=e.dot(p);
        if(std::abs(det)<1.e-15) continue;
        auto const q=delta.cross(e);
        double const u=delta.dot(p)/det,v=ray.dot(q)/det,t=f.dot(q)/det;
        if(u>=-1.e-10 && v>=-1.e-10 && u+v<=1.+1.e-10 && t>=0 && t<=reach)
            nearest=std::min(nearest,t);
    }
    if(inside && !body.collision->faces.empty()) return 0.;
    if(nearest<=reach) return nearest;
    return {};
}

// The owner supplies the nearest static collision distance or infinity if
// unobstructed. A missing/invalid camera cancels the current grab. A missed
// initial press never acquires a body later without release and another press.
class Hand {
    struct Held {uint64_t id;Vec local,hand;};
    std::optional<Held> held;
    bool down=false;
public:
    void cancel() {held.reset();}
    void reset() {cancel();down=false;}
    std::optional<Target> update(bool pressed,View view,std::span<Body const> bodies,double wall) {
        bool const start=pressed && !down;
        down=pressed;
        auto const camera=basis(view);
        if(!pressed || !camera) {cancel();return {};}
        if(start) {
            cancel();
            if(!(wall>0)) return {};
            auto nearest=wall;
            for(auto const& b:bodies) {
                auto const d=hit(b,view.eye,camera->forward);
                if(!d || *d>=nearest) continue;
                auto const offset=camera->forward*(*d);
                held=Held{b.id,inverse(b.rotation,view.eye-b.position+offset),camera->project(offset)};
                nearest=*d;
            }
        }
        if(!held) return {};
        for(auto const& b:bodies) {
            if(b.id!=held->id || !(b.life>0)) continue;
            return Target{b.id,held->local,b.position+b.rotation.apply(held->local),
                          view.eye+camera->restore(held->hand)};
        }
        cancel();
        return {};
    }
};
}
