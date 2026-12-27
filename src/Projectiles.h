#pragma once
#include "ProjectileModels.h"

namespace physics_pro::projectiles {
using Stats=ragdoll::StepStats;
namespace detail {
inline constexpr double radius=.14f;
inline constexpr double dt=ragdoll::dynamics::dt;
struct Gap {Vec normal;double distance;};
inline Gap separation(Vec p,ragdoll::Plane plane) {
    if(!(std::abs(plane.normal.sq()-1.)<1.e-6)) return {};
    return {plane.normal,plane.normal.dot(p)-plane.offset-radius};
}
inline Gap separation(Vec p,debris::Bounds box) {
    if(!box.valid()) return {};
    auto nearest=p;
    for(int k=0;k<3;++k) nearest[k]=std::clamp(p[k],box.min[k],box.max[k]);
    auto delta=p-nearest;
    if(delta.sq()>1.e-24) return {delta.unit(),std::sqrt(delta.sq())-radius};
    // A hit packet may arrive after the center has entered the block.
    Gap best{{},-1.e100};
    for(int k=0;k<3;++k) {
        auto const low=box.min[k]-p[k]-radius,high=p[k]-box.max[k]-radius;
        if(low>best.distance) best={ragdoll::dynamics::xyz[k]*-1.,low};
        if(high>best.distance) best={ragdoll::dynamics::xyz[k],high};
    }
    return best;
}
struct Sweep {
    Vec start,delta;
    double fraction=1.;
    Gap hit{};
    bool invalid=false;
    template<class Obstacle> void test(Obstacle const& obstacle) {
        // Conservative advancement against the closest point. The rounded
        // edges of a swept sphere must not collide as an expanded cube.
        double t=0.;
        for(int i=0;i<18 && t<=fraction;++i) {
            auto g=separation(start+delta*t,obstacle);
            if(!(g.normal.sq()>.99 && std::isfinite(g.distance))) {invalid=true;return;}
            double const closing=-g.normal.dot(delta);
            if(g.distance<=1.e-8) {
                if((closing>0. || g.distance< -1.e-8) && (t<fraction || g.distance<=hit.distance || !hit.normal.sq())) {
                    fraction=t;
                    hit=g;
                }
                return;
            }
            if(closing<=0.) return;
            t+=g.distance/closing;
        }
    }
};
struct Sphere {
    ragdoll::Pose previous{},pose{};
    Vec v{},w{};
    double remainder{};
    template<class Scene> bool step(Scene& scene,debris::Dimension const& dim,Stats& stats) {
        debris::Fluid fluid{};
        if constexpr(requires {scene.fluid(pose.position);}) fluid=scene.fluid(pose.position);
        bool const wet=fluid.wave?fluid.wave->y>=0.:fluid.wet;
        double const decay=(1.-.9f*dt)*(wet?1.-2.355*dt:1.);
        v=(v+debris::acceleration(dim,fluid)*dt)*decay;
        w=w*decay;
        if(!(v.sq()<=4096.*4096. && pose.position.sq()<=1.e16)) {++stats.invalid;return false;}
        double left=dt;
        for(unsigned sweep=0;sweep<8 && left>1.e-9;++sweep) {
            auto const p=pose.position;
            Sweep query{p,v*left};
            Vec const pad{radius,radius,radius};
            debris::Bounds area{p-pad,p+pad};
            area.include(p+query.delta-pad);
            area.include(p+query.delta+pad);
            unsigned count=0;
            bool const ready=scene.visit(area,[&](auto const& obstacle){
                if(++count<=128) query.test(obstacle);
            });
            if(!ready || count>128 || query.invalid) {
                stats.unavailable+=!ready;stats.overflow+=count>128;stats.invalid+=query.invalid;
                return false;
            }
            pose.position=p+query.delta*query.fraction;
            auto const normal=query.hit.normal;
            if(!normal.sq()) break;
            ++stats.contacts;
            left*=1.-query.fraction;
            pose.position=pose.position+normal*(1.e-7-std::min(query.hit.distance,0.));
            double const speed=v.dot(normal);
            if(speed>=0.) continue;
            // Unit mass response. Drag at the contact also rolls the sphere.
            double const impulse=-speed*(speed< -1.?1.75:1.);
            auto const arm=normal*(-radius);
            auto const slip=v-normal*speed+w.cross(arm);
            auto const friction=slip*(-std::min(1./3.5,impulse/std::max(1.e-12,std::sqrt(slip.sq()))));
            v=v+normal*impulse+friction;
            w=w+arm.cross(friction)*(2.5/(radius*radius));
            constexpr double limit=2.*std::numbers::pi;
            if(w.sq()>limit*limit) w=w.unit()*limit;
        }
        pose.rotation.advance(w,dt);
        ++stats.steps;
        return true;
    }
    template<class Scene> Stats advance(double seconds,Scene& scene,debris::Dimension const& dim) {
        Stats result;
        if(!(seconds>=0 && std::isfinite(seconds) && dim.gravity.sq()<=4096.*4096. &&
            dim.buoyancy.sq()<=4096.*4096.)) {++result.invalid;return result;}
        remainder+=std::min(seconds,.25);
        if(remainder+1.e-12>=dt) previous=pose;
        while(remainder+1.e-12>=dt) {
            if(!step(scene,dim,result)) break;
            remainder=std::max(0.,remainder-dt);
        }
        return result;
    }
};
} // namespace detail

// Visual aftermath only. A Shot never mutates or replaces a gameplay actor.
class Remnant {
    std::shared_ptr<detail::Asset const> asset;
    Kind kind{};
    Settings cfg{};
    std::vector<float> remaining;
    ragdoll::Dynamics pieces;
    detail::Sphere sphere;
public:
    template<class Scene,class UnitFloat>
    bool spawn(Library const& library,Shot const& shot,Settings const& settings,Scene& scene,UnitFloat&& unit) {
        auto selected=library.select(shot,settings);
        if(!selected || settings.impact==Impact::Disappear) return false;
        auto delta=shot.position-shot.previous;
        Vec velocity{float(delta.x)*10.f,float(delta.y)*10.f,float(delta.z)*10.f};
        if(!(velocity.sq()<=4096.*4096.)) return false;
        bool const broken=settings.impact==Impact::Shatter;
        auto const q=detail::orientation(shot,0.,true);
        size_t const count=broken?selected->pieces.size():1;
        Remnant next;
        next.asset=std::move(selected);
        next.kind=shot.kind;
        next.cfg=settings;
        next.remaining.reserve(count);
        std::vector<ragdoll::Seed> seeds;
        ragdoll::Rig rig;
        if(broken) {rig.bodies.reserve(count);seeds.reserve(count);}
        for(size_t i=0;i<count;++i) {
            auto const u=float(unit());
            if(!(u>=0.f && u<1.f)) return false;
            auto const lifetime=float(std::max(double(settings.animation.speed),settings.lifetime+u*settings.variance));
            if(!std::isfinite(lifetime)) return false;
            next.remaining.push_back(lifetime);
            auto const& part=broken?next.asset->pieces[i]:next.asset->whole;
            auto const position=shot.position+q.apply(part.offset);
            if(broken) {
                seeds.push_back({position,part.size,velocity,{},q});
                rig.bodies.push_back(i);
            } else {
                next.sphere.pose=next.sphere.previous={position,q};
                next.sphere.v=velocity;
            }
        }
        if(broken) {
            rig.roots=rig.bodies;
            if(!next.pieces.initialize(rig,seeds)) return false;
        }
        // No speculative scene reads when only importing a removed actor.
        // The first physics step sweeps from the captured position.
        (void)scene;
        if(next.expired()) return false;
        *this=std::move(next);
        return true;
    }
    bool triangulated() const {return projectiles::triangulated(cfg);}
    bool expired() const {
        return std::none_of(remaining.begin(),remaining.end(),[](float t){return t>0.f;});
    }
    std::span<float const> lifetimes() const {return remaining;}
    bool bounce() const {return asset && cfg.impact==Impact::Bounce;}
    std::optional<ragdoll::Pose> pose(size_t index,double partial=1.) const {
        if(index>=remaining.size() || remaining[index]<=0.f || !(partial>=0. && partial<=1.)) return {};
        if(!bounce()) return pieces.pose(index,partial);
        return ragdoll::Pose{sphere.previous.position*(1.-partial)+sphere.pose.position*partial,
            ragdoll::dynamics::blend(sphere.previous.rotation,sphere.pose.rotation,partial)};
    }
    template<class Scene> Stats advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        if(expired()) return {};
        auto result=bounce()?sphere.advance(seconds,scene,dim):pieces.advance(seconds,scene,dim,true);
        if(result.invalid || result.unavailable || result.overflow) {remaining.clear();return result;}
        for(unsigned k=0;k<result.steps;++k)
            for(auto& t:remaining) if(t>0.f) t=policy::tick(t,detail::dt);
        return result;
    }
    template<class Emit> bool draw(double partial,Emit&& emit) const {
        if(!(partial>=0. && partial<=1.)) return false;
        for(size_t i=0;i<remaining.size();++i) {
            if(remaining[i]<=0.f) continue;
            auto const current=pose(i,partial);
            if(!current) return false;
            auto const& part=bounce()?asset->whole:asset->pieces[i];
            detail::drawPart(part,i,kind,*current,cfg.shade,policy::appearance(remaining[i],cfg.animation),emit);
        }
        return true;
    }
};
} // namespace physics_pro::projectiles
