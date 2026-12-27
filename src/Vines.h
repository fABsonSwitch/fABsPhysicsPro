#pragma once
#include "VinesSetup.h"
#include <type_traits>

namespace physics_pro::vines {
namespace dyn=ragdoll::dynamics;
namespace policy=ragdoll::policy;

namespace detail {
// The D6 drive is bilateral, unlike the one-sided twist limit. In
// acceleration mode the softness depends on the pair's inverse inertia.
struct Connection {
    dyn::Link link{};
    dyn::Row drive[3]{};
    void prepare(dyn::Body const& a,dyn::Body const& b,Rules const& rules) {
        ragdoll::Limits limits;
        limits.twistHigh=.3926991f;
        limits.twistLow=-limits.twistHigh;
        limits.stiffness=60.f;
        limits.damping=10.f;
        limits.swing1=limits.swing2=std::numbers::pi_v<float>;
        link.prepare(a,b,limits);

        auto q=dyn::product(b.pose.rotation,dyn::inverse(a.pose.rotation));
        if(q.w<0.) q={q.v*(-1.),-q.w};
        auto const error=q.v.unit()*(2.*std::atan2(std::sqrt(q.v.sq()),q.w));
        double const divisor=rules.damping+dyn::dt*rules.stiffness;
        for(int k=0;k<3;++k) {
            auto& row=drive[k];
            row={};
            if(!divisor) continue;
            row.axis=dyn::xyz[k];
            row.spinA=a.invInertia(row.axis);
            row.spinB=b.invInertia(row.axis);
            double const eff=row.axis.dot(row.spinA+row.spinB);
            row.gamma=eff/(dyn::dt*divisor);
            row.inverse=1./(eff+row.gamma);
            row.bias=error[k]*rules.stiffness/divisor;
        }
    }
    void solve(dyn::Body& a,dyn::Body& b) {
        link.solve(a,b);
        for(auto& row:drive) {
            constexpr double cap=100000.*dyn::dt;
            double const delta=-(row.axis.dot(b.w-a.w)+row.bias+row.gamma*row.sum)*row.inverse;
            double const impulse=std::clamp(row.sum+delta,-cap,cap);
            double const change=impulse-row.sum;
            row.sum=impulse;
            a.w=a.w-row.spinA*change;
            b.w=b.w+row.spinB*change;
        }
    }
};
struct Segment {
    Block block;
    Vec origin;
    dyn::Body body;
    Connection joint;
};
struct ObstacleContact {
    dyn::Contact contact;
    Vec velocity;
    void solve(dyn::Body& body) {
        body.v=body.v-velocity;
        contact.solve(body);
        body.v=body.v+velocity;
    }
};
} // namespace detail

class Chain {
    using Body=dyn::Body;
    std::vector<detail::Segment> parts;
    std::vector<detail::ObstacleContact> hits;
    Body hook{};
    Rules rule{};
    double pending{};
    float life{};
    policy::Animation animation{};
    bool released{},paused{};

    Body& parent(size_t i) {return i?parts[i-1].body:hook;}
    bool append(Block const& block,bool growing) {
        if(!block.valid() || size()>=capacity) return false;
        Vec s=block.size;
        if(!s.x || !s.y || !s.z) s={1,1,1};
        s=s.times(rule.hitboxScale);
        for(int k=0;k<3;++k) if(s[k]<.001) return false;
        size_t const i=size();
        detail::Segment part{block,block.offset,{},{}};
        auto& b=part.body;
        b.pose.position=block.cell.position()+block.offset;
        b.half=s*.5;
        b.inverseMass=10./(s.x*s.y*s.z);
        for(int k=0;k<3;++k) b.diagonal[k]=12.*b.inverseMass/(s.sq()-s[k]*s[k]);
        auto& j=part.joint.link.joint;
        if(!i) {
            j.childAnchor={0,(rule.bottomFixed?-1.:1.)*(1.-std::fmod(block.offset.y,1.)),0};
            hook.pose.position=b.pose.position+j.childAnchor;
        } else {
            auto const& p=parts.back();
            Vec const prev=p.block.cell.position()+p.origin;
            Vec const xz=(rule.bottomFixed || growing)?p.origin:block.offset;
            Vec const pivot{block.cell.x+xz.x,double(std::max(block.cell.y,p.block.cell.y)),block.cell.z+xz.z};
            j.parentAnchor=pivot-prev;
            j.childAnchor=pivot-b.pose.position;
            if(growing) {
                auto const& a=p.body;
                b.pose.rotation=a.pose.rotation;
                auto const shift=a.pose.rotation.apply(j.parentAnchor-j.childAnchor);
                b.pose.position=a.pose.position+shift;
                b.velocity=a.velocity+a.angular.cross(shift);
                b.angular=a.angular;
            }
        }
        b.previous=b.pose;
        parts.push_back(part);
        return true;
    }
    template<class Scene>
    bool step(Scene& scene,debris::Dimension const& dim,ragdoll::StepStats& out,bool first) {
        using dyn::dt;
        hits.clear();
        for(size_t i=0;i<size();++i) {
            auto& b=parts[i].body;
            auto const pos=b.pose.position;
            debris::Fluid f{};
            if constexpr(requires {scene.fluid(pos);}) f=scene.fluid(pos);
            bool const wet=f.wave?f.wave->y>=0.:f.wet;
            double const drag=wet?1.-2.355*dt:1.;
            auto const acc=(!released && rule.noGravity && !wet)?Vec{}:debris::acceleration(dim,f);
            b.freeV=(b.velocity+acc*dt)*drag;
            b.freeW=b.angular*drag;
            if constexpr(requires {scene.wind(pos);}) {
                Wind const w=scene.wind(pos);
                auto const dv=windVelocityDelta(w.direction,w.strength);
                b.freeV=b.freeV+Vec{dv.x,dv.y,dv.z};
            }
            if(!(b.freeV.sq()<1.e10 && b.freeW.sq()<1.e10)) {++out.invalid;return false;}
            b.reset();
            if(!i && !released) continue; // attached root mask is zero
            dyn::Shape const shape(b);
            auto const start=hits.size();
            unsigned count=0;
            bool overflow=false,invalid=false;
            bool const available=scene.visit(shape.area(),[&](auto const& object) {
                if(overflow || invalid) return;
                if(++count>128) {overflow=true;return;}
                Vec speed{};
                auto emit=[&](Vec r,Vec n,double gap) {
                    if(hits.size()-start>=64) {overflow=true;return;}
                    hits.push_back({dyn::Contact(i,b,r,n,gap),speed});
                };
                if constexpr(std::is_same_v<std::remove_cvref_t<decltype(object)>,MovingBox>) {
                    speed=object.velocity;
                    invalid=!(speed.sq()<1.e10) || !shape.contacts(object.bounds,emit);
                } else invalid=!shape.contacts(object,emit);
            });
            if(!available || overflow || invalid) {
                out.unavailable+=!available;
                out.overflow+=overflow;
                out.invalid+=invalid;
                return false;
            }
        }
        size_t const begin=released?1:0;
        for(size_t i=begin;i<size();++i) parts[i].joint.prepare(parent(i),parts[i].body,rule);
        for(int pass=0;pass<24;++pass) {
            for(size_t i=begin;i<size();++i) parts[i].joint.solve(parent(i),parts[i].body);
            for(auto& hit:hits) hit.solve(parts[hit.contact.index].body);
        }
        for(auto const& p:parts) {
            if(!(p.body.v.sq()<1.e10 && p.body.w.sq()<1.e10)) {++out.invalid;return false;}
        }
        for(auto& p:parts) {
            auto& b=p.body;
            if(first) b.previous=b.pose;
            b.velocity=b.v;
            b.angular=b.w;
            b.pose.position=b.pose.position+b.v*dt;
            b.pose.rotation.advance(b.w,dt);
        }
        // The root is kinematic even if a different segment is in contact.
        // It never contributes a contact row. Leave obstructed limbs to the solver.
        if(!released) for(size_t i=0;i<(hits.empty()?size():size_t(1));++i) {
            auto const& a=parent(i);
            auto& b=parts[i].body;
            auto const& j=parts[i].joint.link.joint;
            b.pose.position=a.pose.position+a.pose.rotation.apply(j.parentAnchor)-b.pose.rotation.apply(j.childAnchor);
        }
        if(released) life=policy::tick(life,dt);
        ++out.steps;
        out.contacts+=unsigned(hits.size());
        return true;
    }
public:
    static constexpr size_t capacity=256;
    bool initialize(std::span<Block const> bottomToTop,std::optional<Rules> custom={}) {
        if(bottomToTop.empty() || bottomToTop.size()>capacity) return false;
        Chain result;
        result.rule=custom.value_or(defaults(bottomToTop.front().kind));
        if(!result.rule.valid()) return false;
        result.parts.reserve(bottomToTop.size());
        for(size_t i=0;i<bottomToTop.size();++i) {
            if(i && !follows(bottomToTop[i-1],bottomToTop[i])) return false;
            size_t const pos=result.rule.bottomFixed?i:bottomToTop.size()-1-i;
            if(!result.append(bottomToTop[pos],false)) return false;
        }
        *this=std::move(result);
        return true;
    }
    size_t size() const {return parts.size();}
    bool detached() const {return released;}
    bool frozen() const {return paused;}
    void setFrozen(bool freeze) {
        if(paused!=freeze) {
            pending=0.;
            for(auto& p:parts) p.body.previous=p.body.pose;
        }
        paused=freeze;
    }
    bool expired() const {return parts.empty() || (released && life<=0.f);}
    float remaining() const {return released?life:std::numeric_limits<float>::infinity();}
    policy::Appearance appearance() const {
        if(expired()) return {};
        return released?policy::appearance(life,animation):policy::Appearance{1,1};
    }
    Block const* block(size_t i) const {return i<size()?&parts[i].block:nullptr;}
    std::optional<Vec> hookPosition() const {
        if(released || !size()) return {};
        return hook.pose.position;
    }
    Box bounds() const {
        if(!size()) return {{},{}};
        Vec const a=parts.front().block.cell.position(),b=parts.back().block.cell.position();
        Vec const low=a.y<b.y?a:b,high=a.y<b.y?b:a;
        return {low,high+Vec{1,1,1}};
    }
    std::optional<Pose> pose(size_t i,double partial=1.) const {
        if(i>=size() || !std::isfinite(partial)) return {};
        auto const& b=parts[i].body;
        double const t=std::clamp(partial,0.,1.);
        return Pose{b.previous.position*(1.-t)+b.pose.position*t,dyn::blend(b.previous.rotation,b.pose.rotation,t)};
    }
    std::optional<Vec> worldPoint(size_t i,Vec blockLocal,double partial=1.) const {
        auto const p=pose(i,partial);
        if(!p || !blockLocal.valid()) return {};
        return p->position+p->rotation.apply((blockLocal-parts[i].origin)*appearance().scale);
    }
    bool extend(Block const& b) {
        if(released || !size()) return false;
        auto const& tip=parts.back().block;
        return (rule.bottomFixed?follows(tip,b):follows(b,tip)) && append(b,true);
    }
    bool refresh(Block const& b) {
        if(released || !b.valid()) return false;
        for(auto& p:parts) if(p.block.cell==b.cell && p.block.kind==b.kind) {
            p.block=b;
            return true;
        }
        return false;
    }
    // Endpoints are root-first even after a cut. A side-connected vine
    // rechecks the surviving cells beyond the change, in descending Y.
    bool recheck(size_t i) const {return released && rule.sideConnection && i>0 && i<size();}
    bool detach(Cell changed,Chain& fallen,Cut random,Settings const& config={}) {
        if(&fallen==this || released || !fallen.expired() || !config.animation.valid()) return false;
        size_t at=0;
        while(at<size() && parts[at].block.cell!=changed) ++at;
        if(at==size() || !(random.lifeSample>=0 && random.lifeSample<=1)) return false;
        auto const u=random.velocitySamples;
        for(int k=0;k<3;++k) if(!(u[k]>=0. && u[k]<=1.)) return false;
        double const duration=config.lifetime+config.variance*random.lifeSample;
        if(!(config.lifetime>=0. && config.variance>=0. && duration<=std::numeric_limits<float>::max())) return false;
        Chain loose;
        loose.parts.assign(parts.begin()+at,parts.end());
        loose.rule=rule;
        loose.animation=config.animation;
        loose.life=rule.linkedPhysics?float(std::max(.5,duration)):0.f;
        loose.released=true;
        auto& first=loose.parts[loose.size()>1?1:0].body;
        first.velocity={(float(u.x)-.5f)*9.f,(float(u.y)-.5f)*9.f,(float(u.z)-.5f)*9.f};
        parts.resize(at);
        fallen=std::move(loose);
        return true;
    }
    template<class Scene>
    ragdoll::StepStats advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        ragdoll::StepStats stats;
        if(!(seconds>=0. && std::isfinite(seconds))) {++stats.invalid;return stats;}
        if(paused || expired()) return stats;
        pending+=std::min(.25,seconds);
        while(pending+1.e-12>=dyn::dt && !expired()) {
            if(!step(scene,dim,stats,!stats.steps)) {pending=0.;break;}
            pending=std::max(0.,pending-dyn::dt);
        }
        return stats;
    }
};
} // namespace physics_pro::vines
