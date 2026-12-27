#pragma once
#include "PhysicsBurn.h"
#include "RagdollDynamics.h"
#include "RagdollPolicy.h"

namespace physics_pro::ragdoll {
// Source indices remain stable for the mesh. Fixed decorations borrow their
// owner's clock, so an overlay cannot keep a retired joint visible.
class PartFire {
    struct Part {
        combustion::Clock heat;
        float remaining{};
        bool independent{},retired{};
    };
    std::vector<Part> parts;
public:
    template<class Life,class Query>
    void collect(Dynamics const& sim,uint64_t id,Life base,float speed,
                 combustion::Session& session,std::vector<smoke::Source>& output,Query& query) {
        for(size_t i=0;i<sim.sourceCount();++i) {
            auto const* b=sim.thermalBody(i);
            if(!b || (!parts.empty() && parts[i].retired)) continue;
            Part pending;
            auto& part=parts.empty()?pending:parts[i];
            float time=part.independent?part.remaining:base(i);
            auto const emitter=(id*0x9e3779b97f4a7c15ull+i)&0x3fffffffffffffffull;
            if(session.observe(part.heat,time,speed,b->pose.position,b->half,b->velocity,
                               emitter|(uint64_t(1)<<62),output,query)) {
                part.remaining=time;
                part.independent=true;
                if(parts.empty()) {parts.resize(sim.sourceCount());parts[i]=pending;}
            }
        }
    }
    // Update before the solver step. Burning detaches without impact impulses
    // or the blood trigger associated with force-induced joint failures.
    template<class Life>
    bool advance(Dynamics& sim,Life base,double dt) {
        if(parts.empty()) return false;
        bool live=false;
        for(size_t i=0;i<parts.size();++i) {
            auto& p=parts[i];
            if(p.retired || !sim.thermalBody(i)) continue;
            if(!p.independent) {live|=base(i)>0;continue;}
            p.remaining=policy::tick(p.remaining,dt);
            p.heat.advance(dt);
            if(p.heat.spent() || p.remaining<=0.f) {
                p.retired=true;
                sim.retireSource(i);
            } else live=true;
        }
        return live;
    }
    template<class Choice>
    policy::Appearance visual(Dynamics const& sim,size_t i,float base,Choice const& choice) const {
        auto const owner=sim.sourceOwner(i);
        if(owner<parts.size()) {
            auto const& p=parts[owner];
            if(p.retired) return {};
            if(p.heat.burning()) return {p.heat.scale(),1.f};
            if(p.independent) base=p.remaining;
        }
        return base>0?choice.appearance(base):policy::Appearance{};
    }
    float color(Dynamics const& sim,size_t i) const {
        auto const owner=sim.sourceOwner(i);
        return owner<parts.size()?parts[owner].heat.light():1.f;
    }
    bool tracked() const {return !parts.empty();}
};
}
