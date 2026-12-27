#pragma once
#include "RagdollRig.h"
#include "BlockDebris.h"
#include <utility>

namespace physics_pro::ragdoll {
using Rotation=debris::Rotation;
struct Seed {
    Vec position{},size{1,1,1},velocity{},angular{};
    Rotation rotation{};
};
struct Pose {Vec position; Rotation rotation;};
struct Plane {
    // Unit outward normal. The space dot(normal, p) >= offset is clear.
    Vec normal;
    double offset;
};
struct Separation {
    size_t parent,child;
    Vec position;
    double force,torque;
};
struct StepStats {
    unsigned steps{},contacts{},broken{},unavailable{},invalid{},overflow{};
};

namespace dynamics {
inline constexpr double dt=.025;
inline constexpr Vec xyz[]={{1,0,0},{0,1,0},{0,0,1}};
inline Vec absolute(Vec p) {return {std::abs(p.x),std::abs(p.y),std::abs(p.z)};}
inline Rotation inverse(Rotation q) {return {q.v*(-1.),q.w};}
inline Rotation product(Rotation a,Rotation b) {
    return {a.v*b.w+b.v*a.w+a.v.cross(b.v),a.w*b.w-a.v.dot(b.v)};
}
inline Rotation blend(Rotation a,Rotation b,double t) {
    if(a.v.dot(b.v)+a.w*b.w<0.) b={b.v*(-1.),-b.w};
    Rotation q{a.v*(1.-t)+b.v*t,a.w*(1.-t)+b.w*t};
    q.advance({},0.);
    return q;
}
struct Body {
    Pose previous{},pose{};
    Vec half{},diagonal{},velocity{},angular{},freeV{},freeW{},v{},w{};
    double inverseMass{};
    Vec invInertia(Vec n) const {
        return pose.rotation.apply(diagonal.times(inverse(pose.rotation).apply(n)));
    }
    Vec speed(Vec r) const {return v+w.cross(r);}
    void reset() {v=freeV;w=freeW;}
};
struct Row {
    Vec axis{},spinA{},spinB{};
    double inverse{},bias{},gamma{},sum{};
    void linear(Vec n,Body const* a,Body const& b,Vec ra,Vec rb,double error) {
        axis=n;
        auto const ca=ra.cross(n),cb=rb.cross(n);
        spinA=a?a->invInertia(ca):Vec{};
        spinB=b.invInertia(cb);
        inverse=1./((a?a->inverseMass:0.)+b.inverseMass+ca.dot(spinA)+cb.dot(spinB));
        bias=error;
        sum=0;
    }
    // One-sided implicit spring. The cone is circular in v190b.
    void angular(Vec n,Body const& a,Body const& b,double excess,Limits const& limits) {
        *this={};
        if(excess<=0.) return;
        axis=n;
        spinA=a.invInertia(n);
        spinB=b.invInertia(n);
        double const divisor=limits.damping+dt*limits.stiffness;
        gamma=1./(dt*divisor);
        bias=excess*limits.stiffness/divisor;
        inverse=1./(n.dot(spinA+spinB)+gamma);
    }
};
struct Link {
    Joint joint;
    bool broken{};
    Vec ra{},rb{};
    Row xyzRows[3]{},angles[2]{};
    void prepare(Body const& a,Body const& b,Limits const& limits) {
        auto const qa=a.pose.rotation,qb=b.pose.rotation;
        ra=qa.apply(joint.parentAnchor);
        rb=qb.apply(joint.childAnchor);
        auto error=(b.pose.position-a.pose.position)+(rb-ra);
        for(int i=0;i<3;++i) xyzRows[i].linear(xyz[i],&a,b,ra,rb,.4*error[i]/dt);

        auto rel=product(inverse(qa),qb);
        if(rel.w<0.) rel={rel.v*(-1.),-rel.w};
        auto const len=std::hypot(rel.v.x,rel.w);
        auto const twist=len<1.e-10?Rotation{}:Rotation{{rel.v.x/len,0,0},rel.w/len};
        double const angle=2.*std::atan2(twist.v.x,twist.w);
        bool const upper=angle>limits.twistHigh;
        angles[0].angular(qb.apply(xyz[0])*(upper?1.:-1.),a,b,
                          upper?angle-limits.twistHigh:limits.twistLow-angle,limits);
        auto const swing=product(rel,inverse(twist));
        double const flex=2.*std::atan2(std::sqrt(swing.v.sq()),swing.w);
        angles[1].angular(qa.apply(swing.v.unit()),a,b,flex-limits.swing1,limits);
    }
    void solve(Body& a,Body& b) {
        for(auto& row:xyzRows) {
            double const change=-(row.axis.dot(b.speed(rb)-a.speed(ra))+row.bias)*row.inverse;
            row.sum+=change;
            a.v=a.v-row.axis*(change*a.inverseMass);
            b.v=b.v+row.axis*(change*b.inverseMass);
            a.w=a.w-row.spinA*change;
            b.w=b.w+row.spinB*change;
        }
        for(auto& row:angles) if(row.inverse>0.) {
            auto const delta=-(row.axis.dot(b.w-a.w)+row.bias+row.gamma*row.sum)*row.inverse;
            auto const change=std::min(-row.sum,delta);
            row.sum+=change;
            a.w=a.w-row.spinA*change;
            b.w=b.w+row.spinB*change;
        }
    }
    double force() const {return std::sqrt(Vec{xyzRows[0].sum,xyzRows[1].sum,xyzRows[2].sum}.sq())/dt;}
    double torque() const {
        return std::sqrt((angles[0].axis*angles[0].sum+angles[1].axis*angles[1].sum).sq())/dt;
    }
};
struct Contact {
    size_t index;
    Vec arm;
    Row normal{},u{},v{};
    Contact(size_t source,Body const& b,Vec r,Vec n,double gap):index(source),arm(r) {
        normal.linear(n,nullptr,b,{},arm,gap>0.?gap/dt:.2*std::min(0.,gap+.0001)/dt);
        auto const tangent=n.cross(xyz[std::abs(n.x)<.8?0:1]).unit();
        u.linear(tangent,nullptr,b,{},arm,0.);
        v.linear(n.cross(tangent),nullptr,b,{},arm,0.);
    }
    void solve(Body& b) {
        auto apply=[&](Row& row,double impulse) {
            auto const change=impulse-row.sum;
            row.sum=impulse;
            b.v=b.v+row.axis*(change*b.inverseMass);
            b.w=b.w+row.spinB*change;
        };
        apply(normal,std::max(0.,normal.sum-(normal.axis.dot(b.speed(arm))+normal.bias)*normal.inverse));
        auto const speed=b.speed(arm);
        double const x=u.sum-u.axis.dot(speed)*u.inverse,y=v.sum-v.axis.dot(speed)*v.inverse;
        auto const length2=x*x+y*y;
        double const scale=length2>normal.sum*normal.sum?normal.sum/std::sqrt(length2):1.;
        apply(u,x*scale);
        apply(v,y*scale);
    }
};

// Speculative support points. Test all 15 box axes before constructing a
// contact patch, including edge/edge normals for tilted parts on stairs.
struct Shape {
    Vec center,half,axis[3],extent{},corner[8]{};
    Vec travel;
    double spinMargin,margin;
    explicit Shape(Body const& body):center(body.pose.position),half(body.half),
        travel(body.freeV*dt),spinMargin(.001+dt*std::sqrt(half.sq()*body.freeW.sq())),
        margin(spinMargin+std::sqrt(travel.sq())) {
        for(int i=0;i<3;++i) {
            axis[i]=body.pose.rotation.apply(xyz[i]);
            extent=extent+absolute(axis[i])*half[i];
            for(int k=0;k<8;++k) corner[k]=corner[k]+axis[i]*((k&(1<<i))?half[i]:-half[i]);
        }
    }
    debris::Bounds area() const {
        auto const span=extent+Vec{spinMargin,spinMargin,spinMargin};
        debris::Bounds result{center-span,center+span};
        result.include(center+travel-span);
        result.include(center+travel+span);
        return result;
    }
    template<class Emit> bool contacts(Plane plane,Emit&& emit) const {
        if(!plane.normal.valid() || std::abs(plane.normal.sq()-1.)>1.e-6 || !std::isfinite(plane.offset)) return false;
        for(auto r:corner) {
            double const gap=plane.normal.dot(center+r)-plane.offset;
            if(gap<=margin) emit(r,plane.normal,gap);
        }
        return true;
    }
    template<class Emit> bool contacts(debris::Bounds box,Emit&& emit) const {
        if(!box.valid()) return false;
        auto const delta=center-box.center(),boxHalf=box.size()*.5;
        Vec n{};
        double gap=-1.e100,offset=0.;
        auto test=[&](Vec d) {
            if(d.sq()<1.e-16) return true;
            auto const unit=d.unit();
            auto const reach=absolute(unit).dot(boxHalf);
            double separation=std::abs(unit.dot(delta))-reach;
            for(int i=0;i<3;++i) separation-=half[i]*std::abs(axis[i].dot(unit));
            auto const outward=unit*(unit.dot(delta)<0.?-1.:1.);
            if(separation>spinMargin+std::max(0.,-outward.dot(travel))) return false;
            if(separation>gap) {
                n=outward;
                gap=separation;
                offset=reach;
            }
            return true;
        };
        for(auto d:xyz) if(!test(d)) return true;
        for(auto d:axis) {
            if(!test(d)) return true;
            for(auto base:xyz) if(!test(d.cross(base))) return true;
        }
        bool any=false;
        Vec fallback{};
        double nearest=1.e100;
        for(auto r:corner) {
            auto const d=delta+r;
            auto const distance=d.dot(n)-offset;
            if(distance>margin) continue;
            auto const projected=d-n*distance;
            Vec bounded{};
            for(int i=0;i<3;++i) bounded[i]=std::clamp(projected[i],-boxHalf[i],boxHalf[i]);
            auto const error=(projected-bounded).sq();
            if(error<1.e-14) {emit(r,n,distance);any=true;}
            if(error<nearest) {nearest=error;fallback=bounded-delta+n*gap;}
        }
        if(!any && nearest<1.e100) emit(fallback,n,gap);
        return true;
    }
};
} // namespace dynamics

class Dynamics {
    using Body=dynamics::Body;
    struct Slot {size_t owner=partCap; Vec shift{};};
    std::vector<Body> bodies;
    std::vector<Slot> slots;
    std::vector<size_t> sources;
    std::vector<dynamics::Link> links;
    std::vector<dynamics::Contact> contacts;
    std::vector<Separation> events;
    Limits limits;
    double remainder{};
    bool dynamic(size_t i) const {return i<slots.size() && slots[i].owner==i;}
    static bool safe(Vec v) {return v.sq()<=4096.*4096.;}
    static bool located(Vec p) {return p.sq()<=1.e16;}
    bool build(Rig const& rig,std::span<Seed const> seeds) {
        limits=rig.limits;
        if(!rig.settings.valid() || seeds.empty() || seeds.size()>partCap || rig.bodies.empty() ||
           rig.bodies.size()+rig.attachments.size()!=seeds.size() || rig.joints.size()>=rig.bodies.size() ||
           limits.swing1!=limits.swing2 || !(limits.swing1>0 && limits.swing1<=3.142) ||
           !(limits.twistLow>=-3.142 && limits.twistLow<limits.twistHigh && limits.twistHigh<=3.142) ||
           !(limits.stiffness>0 && std::isfinite(limits.stiffness) && limits.damping>=0 && std::isfinite(limits.damping)) ||
           (limits.breakForce && !(*limits.breakForce>0 && std::isfinite(*limits.breakForce)))) return false;
        bodies.resize(seeds.size());
        slots.resize(seeds.size());
        sources=rig.bodies;
        for(auto i:sources) {
            if(i>=seeds.size() || slots[i].owner!=partCap) return false;
            auto const& seed=seeds[i];
            auto const s=seed.size;
            auto q=seed.rotation;
            auto const norm=q.w*q.w+q.v.sq();
            if(!(norm>1.e-12 && std::isfinite(norm)) || !located(seed.position) ||
               !safe(seed.velocity) || !safe(seed.angular)) return false;
            for(int j=0;j<3;++j) if(!(s[j]>=.001 && s[j]<=64.)) return false;
            q.advance({},0.);
            auto& b=bodies[i];
            slots[i].owner=i;
            b.pose=b.previous={seed.position,q};
            b.velocity=seed.velocity;b.angular=seed.angular;
            b.half=s*.5;
            b.inverseMass=10./(s.x*s.y*s.z);
            for(int j=0;j<3;++j) b.diagonal[j]=12.*b.inverseMass/(s.sq()-s[j]*s[j]);
        }
        for(auto const& a:rig.attachments) {
            if(!dynamic(a.parent) || a.child>=slots.size() || slots[a.child].owner!=partCap || !safe(a.shift)) return false;
            slots[a.child]={a.parent,a.shift};
        }
        std::array<size_t,partCap> parents{};
        parents.fill(partCap);
        for(auto const& j:rig.joints) {
            if(!dynamic(j.parent) || !dynamic(j.child) || parents[j.child]!=partCap ||
               !safe(j.parentAnchor) || !safe(j.childAnchor)) return false;
            for(auto i=j.parent;i!=partCap;i=parents[i]) if(i==j.child) return false;
            parents[j.child]=j.parent;
            links.push_back({j});
        }
        contacts.reserve(8*sources.size());
        events.reserve(links.size());
        return true;
    }
    template<class Scene>
    bool step(Scene& scene,debris::Dimension const& dim,StepStats& result,bool tickInterpolation) {
        using dynamics::dt;
        contacts.clear();
        for(auto i:sources) {
            auto& b=bodies[i];
            debris::Fluid f{};
            if constexpr(requires {scene.fluid(b.pose.position);}) f=scene.fluid(b.pose.position);
            bool const wet=f.wave?f.wave->y>=0.:f.wet;
            double const drag=wet?1.-2.355*dt:1.;
            b.freeV=(b.velocity+debris::acceleration(dim,f)*dt)*drag;
            b.freeW=b.angular*drag;
            if(!safe(b.freeV) || !safe(b.freeW)) {++result.invalid;return false;}
            dynamics::Shape const shape(b);
            size_t const first=contacts.size();
            unsigned count=0;
            bool overflow=false,invalid=false;
            auto emit=[&](Vec r,Vec n,double gap) {
                for(size_t k=first;k<contacts.size();++k) {
                    auto& c=contacts[k];
                    if((c.arm-r).sq()<1.e-14 && (c.normal.axis-n).sq()<1.e-14) {
                        // A stair and its support block can project to the
                        // same corner. Keep the stronger contact in either order.
                        dynamics::Contact candidate(i,b,r,n,gap);
                        if(candidate.normal.bias<c.normal.bias) c=candidate;
                        return;
                    }
                }
                if(contacts.size()-first>=64) {overflow=true;return;}
                contacts.emplace_back(i,b,r,n,gap);
            };
            bool const ready=scene.visit(shape.area(),[&](auto const& obstacle) {
                if(++count>128) overflow=true;
                if(!overflow && !shape.contacts(obstacle,emit)) invalid=true;
            });
            if(!ready || overflow || invalid) {
                result.unavailable+=!ready;result.overflow+=overflow;result.invalid+=invalid;
                return false;
            }
        }
        auto solve=[&] {
            for(auto i:sources) bodies[i].reset();
            for(auto& c:contacts) c.normal.sum=c.u.sum=c.v.sum=0.;
            for(auto& l:links) if(!l.broken) l.prepare(bodies[l.joint.parent],bodies[l.joint.child],limits);
            for(int k=0;k<32;++k) {
                for(auto& l:links) if(!l.broken) l.solve(bodies[l.joint.parent],bodies[l.joint.child]);
                for(auto& c:contacts) c.solve(bodies[c.index]);
            }
        };
        solve();
        // Re-solve from free motion so severed links cannot impart a final
        // impulse. New failures caused by load redistribution wait one tick.
        size_t const first=events.size();
        if(limits.breakForce) for(auto& l:links) if(!l.broken) {
            double const force=l.force(),torque=l.torque();
            if(force>*limits.breakForce || torque>*limits.breakForce) {
                auto const& j=l.joint;
                events.push_back({j.parent,j.child,bodies[j.parent].pose.position+l.ra,force,torque});
                l.broken=true;
            }
        }
        if(events.size()!=first) solve();
        for(auto i:sources) {
            auto const& b=bodies[i];
            if(!safe(b.v) || !safe(b.w) || !located(b.pose.position+b.v*dt)) {
                for(size_t k=first;k<events.size();++k)
                    for(auto& l:links) if(l.joint.child==events[k].child) l.broken=false;
                events.resize(first);
                ++result.invalid;
                return false;
            }
        }
        for(auto i:sources) {
            auto& b=bodies[i];
            if(!result.steps || !tickInterpolation) b.previous=b.pose;
            b.velocity=b.v;b.angular=b.w;
            b.pose.position=b.pose.position+b.v*dt;
            b.pose.rotation.advance(b.w,dt);
        }
        for(auto const& c:contacts) if(c.normal.sum>0.) ++result.contacts;
        result.broken+=unsigned(events.size()-first);
        ++result.steps;
        return true;
    }
public:
    size_t sourceCount() const {return slots.size();}
    size_t sourceOwner(size_t i) const {return i<slots.size()?slots[i].owner:partCap;}
    dynamics::Body const* thermalBody(size_t i) const {
        return dynamic(i) && bodies[i].inverseMass>0.?&bodies[i]:nullptr;
    }
    void retireSource(size_t i) {
        if(!thermalBody(i)) return;
        for(auto& link:links)
            if(link.joint.parent==i || link.joint.child==i) link.broken=true;
        std::erase(sources,i);
        bodies[i].inverseMass=0.;
    }
    // Seed indices match the source mesh order, not the tree traversal.
    // A failed initialize leaves the last complete simulation intact.
    bool initialize(Rig const& rig,std::span<Seed const> seeds) {
        Dynamics next;
        if(!next.build(rig,seeds)) return false;
        *this=std::move(next);
        return true;
    }
    template<class Scene> StepStats advance(double seconds,Scene& scene,debris::Dimension const& dim={},bool tickInterpolation=false) {
        StepStats result;
        events.clear();
        if(sources.empty() || !(seconds>=0. && std::isfinite(seconds)) ||
           !safe(dim.gravity) || !safe(dim.buoyancy)) {++result.invalid;return result;}
        remainder+=std::min(seconds,.25);
        while(remainder+1.e-12>=dynamics::dt) {
            if(!step(scene,dim,result,tickInterpolation)) {remainder=0;break;}
            remainder=std::max(0.,remainder-dynamics::dt);
        }
        return result;
    }
    std::optional<Pose> pose(size_t source,double alpha=1.,double scale=1.) const {
        if(source>=slots.size() || !std::isfinite(alpha) || !std::isfinite(scale)) return {};
        auto const& slot=slots[source];
        auto const& b=bodies[slot.owner];
        double const t=std::clamp(alpha,0.,1.);
        auto const q=dynamics::blend(b.previous.rotation,b.pose.rotation,t);
        return Pose{b.previous.position*(1.-t)+b.pose.position*t+q.apply(slot.shift*scale),q};
    }
    bool impulse(size_t source,Vec worldImpulse,Vec localOffset={}) {
        if(!thermalBody(source) || !safe(worldImpulse) || !safe(localOffset)) return false;
        auto& b=bodies[source];
        auto const v=b.velocity+worldImpulse*b.inverseMass;
        auto const w=b.angular+b.invInertia(b.pose.rotation.apply(localOffset).cross(worldImpulse));
        if(!safe(v) || !safe(w)) return false;
        b.velocity=v;b.angular=w;
        return true;
    }
    // Valid until the next advance/initialize. Copy for deferred playback.
    std::span<Separation const> breaks() const {return events;}
    bool broken(size_t i) const {return i<links.size() && links[i].broken;}
    double partial() const {return remainder/dynamics::dt;}
};
} // namespace physics_pro::ragdoll
