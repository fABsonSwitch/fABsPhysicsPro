#pragma once
#include "Vines.h"

namespace physics_pro::hardware {
using vines::Cell;
using vines::Box;
using vines::Vec;
using vines::Pose;
using vines::Wind;
using vines::MovingBox;
using vines::Cut;
using vines::Settings;
using ragdoll::Rotation;
namespace dyn=ragdoll::dynamics;
namespace policy=ragdoll::policy;

// The defaults are an ordinary chain link. A single free axis replaces
// the three angular drives on a hinge or a parallel-strap sign.
enum class Axis : int { Any=-1,X=0,Y=1,Z=2 };
struct Drive {
    float stiffness=60.f,damping=40.f;
    Axis axis=Axis::Any;
    double target{}; // radians relative to the acquired mesh
};
inline Rotation rotation(Axis axis,double radians) {
    if(axis==Axis::Any) return {};
    return {dyn::xyz[int(axis)]*std::sin(.5*radians),std::cos(.5*radians)};
}
struct Link {
    dyn::Body body{};
    vines::detail::Connection constraint{};
    Drive drive{};
    bool collision=true;
    void prepare(dyn::Body const& parent) {
        vines::Rules rule;
        rule.stiffness=drive.stiffness;
        rule.damping=drive.damping;
        constraint.prepare(parent,body,rule);
        if(drive.axis==Axis::Any) return;
        // PhysX FREE axes have no angular stop. Restore errors on the
        // two LOCKED axes independently of the driven degree of freedom.
        for(auto& row:constraint.link.angles) row={};
        auto rel=dyn::product(dyn::inverse(parent.pose.rotation),body.pose.rotation);
        if(rel.w<0.) rel={rel.v*(-1.),-rel.w};
        auto const error=rel.v.unit()*(2.*std::atan2(std::sqrt(rel.v.sq()),rel.w));
        for(int k=0;k<3;++k) {
            auto& row=constraint.drive[k];
            row={};
            row.axis=parent.pose.rotation.apply(dyn::xyz[k]);
            row.spinA=parent.invInertia(row.axis);
            row.spinB=body.invInertia(row.axis);
            auto const eff=row.axis.dot(row.spinA+row.spinB);
            if(k==int(drive.axis)) {
                double const divisor=drive.damping+dyn::dt*drive.stiffness;
                if(!divisor) continue;
                row.bias=(error[k]-drive.target)*drive.stiffness/divisor;
                row.gamma=eff/(dyn::dt*divisor);
            } else row.bias=.4*error[k]/dyn::dt;
            row.inverse=1./(eff+row.gamma);
        }
    }
};
class Solver {
    std::vector<Link> links;
    std::vector<vines::detail::ObstacleContact> hits;
    dyn::Body root{};
    Vec destination{};
    bool loose{},paused{};
    double pending{};
    float life{};
    policy::Animation animation{};
    dyn::Body& parent(size_t i) {return i?links[i-1].body:root;}
    template<class Scene>
    bool step(Scene& scene,debris::Dimension const& dim,ragdoll::StepStats& out,Vec anchor,bool first) {
        using dyn::dt;
        root.v=(anchor-root.pose.position)*(1./dt);
        hits.clear();
        for(size_t i=0;i<size();++i) {
            auto& b=links[i].body;
            auto const p=b.pose.position;
            debris::Fluid fluid{};
            if constexpr(requires{scene.fluid(p);}) fluid=scene.fluid(p);
            bool const wet=fluid.wave?fluid.wave->y>=0.:fluid.wet;
            double const drag=wet?1.-2.355*dt:1.;
            b.freeV=(b.velocity+debris::acceleration(dim,fluid)*dt)*drag;
            b.freeW=b.angular*drag;
            if constexpr(requires{scene.wind(p);}) {
                Wind const wind=scene.wind(p);
                auto const kick=windVelocityDelta(wind.direction,wind.strength);
                b.freeV=b.freeV+Vec{kick.x,kick.y,kick.z};
            }
            if(!(b.freeV.sq()<1.e10 && b.freeW.sq()<1.e10)) {++out.invalid;return false;}
            b.reset();
            if(!loose && !links[i].collision) continue;
            dyn::Shape const shape(b);
            size_t const start=hits.size();
            bool invalid=false,overflow=false;
            unsigned count=0;
            bool const ready=scene.visit(shape.area(),[&](auto const& item) {
                if(invalid || overflow) return;
                if(++count>128) {overflow=true;return;}
                Vec velocity{};
                auto emit=[&](Vec r,Vec n,double gap) {
                    if(hits.size()-start>=64) {overflow=true;return;}
                    hits.push_back({dyn::Contact(i,b,r,n,gap),velocity});
                };
                if constexpr(std::is_same_v<std::remove_cvref_t<decltype(item)>,MovingBox>) {
                    velocity=item.velocity;
                    invalid=!(velocity.sq()<1.e10) || !shape.contacts(item.bounds,emit);
                } else invalid=!shape.contacts(item,emit);
            });
            if(!ready || invalid || overflow) {
                out.unavailable+=!ready;out.invalid+=invalid;out.overflow+=overflow;
                return false;
            }
        }
        size_t const begin=loose?1:0;
        for(size_t i=begin;i<size();++i) links[i].prepare(parent(i));
        for(int pass=0;pass<24;++pass) {
            for(size_t i=begin;i<size();++i) links[i].constraint.solve(parent(i),links[i].body);
            for(auto& hit:hits) hit.solve(links[hit.contact.index].body);
        }
        for(auto const& l:links) if(!(l.body.v.sq()<1.e10 && l.body.w.sq()<1.e10)) {
            ++out.invalid;
            return false;
        }
        if(first) root.previous=root.pose;
        root.pose.position=anchor;
        for(size_t i=0;i<size();++i) {
            auto& b=links[i].body;
            if(first) b.previous=b.pose;
            b.velocity=b.v;
            b.angular=b.w;
            b.pose.position=b.pose.position+b.v*dt;
            b.pose.rotation.advance(b.w,dt);
            if(i<begin) continue;
            auto const& a=parent(i);
            auto const axis=links[i].drive.axis;
            if(axis!=Axis::Any) {
                auto const rel=dyn::product(dyn::inverse(a.pose.rotation),b.pose.rotation);
                double const angle=2.*std::atan2(rel.v[int(axis)],rel.w);
                b.pose.rotation=dyn::product(a.pose.rotation,rotation(axis,angle));
            }
            auto const& j=links[i].constraint.link.joint;
            b.pose.position=a.pose.position+a.pose.rotation.apply(j.parentAnchor)-b.pose.rotation.apply(j.childAnchor);
        }
        if(loose) life=policy::tick(life,dt);
        ++out.steps;
        out.contacts+=unsigned(hits.size());
        return true;
    }
public:
    static constexpr size_t capacity=vines::Chain::capacity;
    size_t size() const {return links.size();}
    bool detached() const {return loose;}
    bool expired() const {return !size() || (loose && life<=0.f);}
    float remaining() const {return loose?life:std::numeric_limits<float>::infinity();}
    policy::Appearance appearance() const {
        if(expired()) return {};
        return loose?policy::appearance(life,animation):policy::Appearance{1,1};
    }
    bool frozen() const {return paused;}
    void setFrozen(bool value) {
        if(value!=paused) {
            pending=0.;
            root.previous=root.pose;
            for(auto& l:links) l.body.previous=l.body.pose;
        }
        paused=value;
    }
    bool moveAnchor(Vec next) {
        if(loose || !size() || !((next-root.pose.position).sq()<=16.)) return false;
        destination=next;
        return true;
    }
    std::optional<Vec> anchor() const {
        if(loose || !size()) return {};
        return root.pose.position;
    }
    bool append(Vec center,Vec extent,Vec parentAnchor,Vec childAnchor,Drive drive,bool collision) {
        if(loose || size()>=capacity || !center.valid() || !parentAnchor.valid() || !childAnchor.valid() ||
           int(drive.axis)<-1 || int(drive.axis)>2 || !std::isfinite(drive.target) ||
           !(drive.stiffness>0 && drive.stiffness<=1.e6f && drive.damping>=0 && drive.damping<=1.e6f)) return false;
        for(int k=0;k<3;++k) if(!(extent[k]>=.001 && extent[k]<=64.)) return false;
        Link link;
        link.drive=drive;
        link.collision=collision;
        auto& b=link.body;
        b.half=extent*.5;
        b.inverseMass=10./(extent.x*extent.y*extent.z);
        for(int k=0;k<3;++k) b.diagonal[k]=12.*b.inverseMass/(extent.sq()-extent[k]*extent[k]);
        auto& j=link.constraint.link.joint;
        j.parentAnchor=parentAnchor;
        j.childAnchor=childAnchor;
        if(!size()) {
            destination=center+childAnchor-parentAnchor;
            root.pose.position=destination;
            root.previous=root.pose;
        }
        auto const& a=parent(size());
        auto const shift=a.pose.rotation.apply(parentAnchor-childAnchor);
        b.pose.position=a.pose.position+shift;
        b.pose.rotation=a.pose.rotation;
        b.velocity=a.velocity+a.angular.cross(shift);
        b.angular=a.angular;
        b.previous=b.pose;
        links.push_back(link);
        return true;
    }
    Drive const* drive(size_t i) const {return i<size()?&links[i].drive:nullptr;}
    bool target(double radians) {
        if(!size() || loose || !(std::abs(radians)<=std::numbers::pi)) return false;
        links.front().drive.target=radians;
        return true;
    }
    std::optional<Pose> pose(size_t i,double partial=1.) const {
        if(i>=size() || !std::isfinite(partial)) return {};
        auto const& b=links[i].body;
        auto const t=std::clamp(partial,0.,1.);
        auto const q=dyn::blend(b.previous.rotation,b.pose.rotation,t);
        auto p=b.previous.position*(1.-t)+b.pose.position*t;
        if(!loose && !i) {
            auto const& j=links.front().constraint.link.joint;
            p=root.previous.position*(1.-t)+root.pose.position*t+j.parentAnchor-q.apply(j.childAnchor);
        }
        return Pose{p,q};
    }
    bool detach(size_t i,Solver& fallen,Cut sample,bool linked,Settings const& options={}) {
        if(this==&fallen || loose || !fallen.expired() || i>=size() || !options.animation.valid()) return false;
        if(!(sample.lifeSample>=0 && sample.lifeSample<=1)) return false;
        auto const r=sample.velocitySamples;
        for(int k=0;k<3;++k) if(!(r[k]>=0. && r[k]<=1.)) return false;
        double const seconds=options.lifetime+options.variance*sample.lifeSample;
        if(!(options.lifetime>=0. && options.variance>=0. && seconds<=std::numeric_limits<float>::max())) return false;
        Solver next;
        next.loose=true;
        next.links.assign(links.begin()+i,links.end());
        next.life=linked?float(std::max(.5,seconds)):0.f;
        next.animation=options.animation;
        next.links[next.size()>1?1:0].body.velocity={(float(r.x)-.5f)*9.f,(float(r.y)-.5f)*9.f,(float(r.z)-.5f)*9.f};
        links.resize(i);
        fallen=std::move(next);
        return true;
    }
    template<class Scene>
    ragdoll::StepStats advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        ragdoll::StepStats stats;
        if(!(seconds>=0. && std::isfinite(seconds))) {++stats.invalid;return stats;}
        if(expired() || paused) return stats;
        pending+=std::min(.25,seconds);
        auto const start=root.pose.position;
        int const count=int((pending+1.e-12)/dyn::dt);
        for(int i=1;i<=count && !expired();++i) {
            auto const anchorPos=start+(destination-start)*(double(i)/count);
            if(!step(scene,dim,stats,anchorPos,i==1)) {pending=0.;break;}
            pending=std::max(0.,pending-dyn::dt);
        }
        return stats;
    }
};

inline bool wood(std::string_view material) {
    constexpr std::string_view names[]={"oak","dark_oak","spruce","acacia","birch","jungle","warped",
        "crimson","mangrove","cherry","bamboo","pale_oak"};
    for(auto id:names) if(id==material) return true;
    return false;
}
inline bool copper(std::string_view material) {
    if(material.starts_with("waxed_")) material.remove_prefix(6);
    return material=="copper" || material=="exposed_copper" || material=="weathered_copper" ||
           material=="oxidized_copper";
}
} // namespace physics_pro::hardware
