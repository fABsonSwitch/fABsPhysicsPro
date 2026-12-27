#pragma once
#include "BlockDebrisGrab.h"

namespace physics_pro::debris::grab {
// A missing cell must not make an obstruction disappear. An open ray uses
// infinity so a body exactly at reach remains selectable.
template<class Scene>
double wallDistance(Scene& scene,View const& view) {
    auto camera=basis(view);
    if(!camera) return 0;
    auto const dir=camera->forward;
    Bounds area{view.eye,view.eye};
    area.include(view.eye+dir*reach);
    double nearest=std::numeric_limits<double>::infinity();
    bool const valid=scene.visit(area,[&](Bounds const& box) {
        if(!box.valid()) return;
        double nearPlane=0,farPlane=reach;
        for(int i=0;i<3;++i) {
            if(std::abs(dir[i])<1.e-14) {
                if(view.eye[i]<box.min[i] || view.eye[i]>box.max[i]) return;
                continue;
            }
            auto a=(box.min[i]-view.eye[i])/dir[i],b=(box.max[i]-view.eye[i])/dir[i];
            nearPlane=std::max(nearPlane,std::min(a,b));
            farPlane=std::min(farPlane,std::max(a,b));
            if(nearPlane>farPlane) return;
        }
        nearest=std::min(nearest,nearPlane);
    });
    return valid?nearest:0.;
}
// Rotate local axes from the picked orientation by the camera's change in
// orientation. Each joint frame is an inverse initial pose times the common
// world-space hit translation in the reference. The initial orientation
// offset therefore survives grabbing an already tilted object.
struct Frame {
    Vec x,y,z;
    Vec apply(Vec p) const {return x*p.x+y*p.y+z*p.z;}
};
inline Vec turn(Frame const& target,Rotation const& q) {
    // World-space delta matrix R_target * transpose(R_current).
    auto const x=target.apply(inverse(q,{1,0,0}));
    auto const y=target.apply(inverse(q,{0,1,0}));
    auto const z=target.apply(inverse(q,{0,0,1}));
    Vec const axis{y.z-z.y,z.x-x.z,x.y-y.x};
    double const cosine=std::clamp((x.x+y.y+z.z-1.)*.5,-1.,1.);
    auto const s=std::sqrt(axis.sq())*.5;
    if(s>1.e-8) return axis*(std::atan2(s,cosine)/(2.*s));
    if(cosine>=0) return axis*.5;
    // The skew part vanishes at a half turn. The longest column of R+I
    // still lies on the correct rotation axis.
    Vec best=x+Vec{1,0,0};
    for(auto const& v:{y+Vec{0,1,0},z+Vec{0,0,1}}) if(v.sq()>best.sq()) best=v;
    return best.unit()*std::acos(-1.);
}

inline double servo(double error,double velocity,double mass,double dt,Drive const& d) {
    // Implicit damped spring, capped per drive axis in force units.
    if(!(mass>0) || !(dt>0)) return 0;
    double const k=d.stiffness,c=d.damping+k*dt;
    double const impulse=dt*(k*error-c*velocity)/(mass+c*dt);
    return std::clamp(impulse,-d.forceLimit*dt/mass,d.forceLimit*dt/mass);
}

class Joint {
    Hand hand;
    std::optional<Target> target;
    Frame reference{},desired{};
public:
    void cancel() {hand.cancel();target.reset();}
    void reset() {hand.reset();target.reset();}
    uint64_t id() const {return target?target->id:0;}
    bool update(bool held,View view,std::span<Body const> bodies,double wall) {
        auto const previous=id();
        target=hand.update(held,view,bodies,wall);
        if(!target) return false;
        auto camera=basis(view);
        if(!camera) {cancel();return false;}
        if(previous!=target->id) {
            auto const it=std::find_if(bodies.begin(),bodies.end(),[&](Body const& b){return b.id==id();});
            if(it==bodies.end()) {cancel();return false;}
            auto local=[&](Vec axis){return camera->project(it->rotation.apply(axis));};
            reference={local({1,0,0}),local({0,1,0}),local({0,0,1})};
        }
        desired={camera->restore(reference.x),camera->restore(reference.y),camera->restore(reference.z)};
        return true;
    }
    void step(std::span<Body> bodies,double dt) {
        if(!target) return;
        if(!(dt>0 && dt<=.25)) {cancel();return;}
        for(auto& b:bodies) {
            if(b.id!=target->id) continue;
            if(!(b.life>0) || !b.collision || !b.position.valid() || !b.velocity.valid() ||
               !b.angular.valid() || !b.size.valid()) break;
            auto const mass=b.mass();
            auto const size=b.collision->box.size().times(b.size);
            auto const error=(target->handAnchor-b.position)-desired.apply(target->localAnchor);
            auto const angle=inverse(b.rotation,turn(desired,b.rotation));
            auto spin=inverse(b.rotation,b.angular);
            if(!(mass>0) || !std::isfinite(mass) || !size.valid() || !error.valid() ||
               !spin.valid() || !angle.valid()) break;
            auto velocity=b.velocity;
            for(int i=0;i<3;++i) {
                auto const r=size[(i+1)%3],s=size[(i+2)%3];
                double const inertia=mass*(r*r+s*s)/12.;
                velocity[i]+=servo(error[i],velocity[i],mass,dt,target->drive);
                spin[i]+=servo(angle[i],spin[i],inertia,dt,target->drive);
            }
            auto const angular=b.rotation.apply(spin);
            if(!velocity.valid() || !angular.valid()) break;
            b.velocity=velocity;b.angular=angular;
            b.still=0;b.sleeping=false;
            return;
        }
        cancel();
    }
};

// Can wrap the contact feedback instance without saving a callback pointer.
// The caller samples camera, key state and nearest static hit once per tick.
template<class Events=StepEvents>
struct WithGrab : Events {
    Joint joint;
    void drive(std::span<Body> bodies,double dt) override {
        Events::drive(bodies,dt);
        joint.step(bodies,dt);
    }
};
}
