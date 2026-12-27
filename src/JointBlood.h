#pragma once
#include "RagdollMesh.h"
#include "RagdollPolicy.h"

namespace physics_pro::ragdoll::blood {
struct Limits {
    size_t maxParticles=partCap;
    double lifetime=.1,variance=3.;
    policy::Animation animation{};
    bool valid() const {
        return maxParticles<=partCap && std::isfinite(lifetime) && lifetime>=0. &&
               std::isfinite(variance) && variance>=0. && animation.valid();
    }
};
struct Drop {
    size_t separation{};
    Seed seed{};
    Vec tint{};
    float lifetime{},remaining{};
};

// The Java spawner packs B,G,R in increasing byte order. The renderer
// then reads bytes 2,1,0, each with a 1/255 float multiplier.
inline Vec color(float intensity) {
    auto channel=[&](float base) {return float(int(base*intensity*255.f))*(1.f/255.f);};
    return {channel(.77f),channel(.1f),channel(.1f)};
}
namespace detail {
inline bool unit(float u) {return u>=0.f && u<1.f;}
template<class UnitFloat> bool sample(Drop& drop,Vec anchor,Limits const& limits,UnitFloat& random) {
    float const size=float(random()),shade=float(random()),duration=float(random());
    if(!unit(size) || !unit(shade) || !unit(duration)) return false;
    float const length=.03f*size+.08f;
    drop.seed.position=anchor;
    drop.seed.size={length,length,length};
    drop.tint=color(shade*.2f+.8f);
    // PhysicsEntity.Type.PARTICLE uses double config fields, whereas
    // MOB lifetimes are combined in float precision.
    drop.lifetime=drop.remaining=float(std::max(double(limits.animation.speed),
        limits.lifetime+double(duration)*limits.variance));
    return std::isfinite(drop.lifetime);
}
template<class UnitFloat> bool motion(Drop& drop,UnitFloat& random) {
    std::array<float,7> u{};
    for(auto& sample:u) {
        sample=float(random());
        if(!unit(sample)) return false;
    }
    float const x=u[0]-.5f,y=u[1]-.5f,z=u[2]-.5f;
    float const length2=x*x+y*y+z*z;
    if(length2>0.f) {
        float const inv=1.f/std::sqrt(length2),speed=u[3]*2.f+1.f;
        drop.seed.velocity={x*inv*speed,y*inv*speed,z*inv*speed};
    }
    drop.seed.angular={u[4]*4.f,u[5]*4.f,u[6]*4.f};
    return true;
}
} // namespace detail

// One independently owned set of drops per call to Dynamics::breaks().
// The caller owns its lifetime, white texture and global particle budget.
class Burst {
    std::vector<Drop> drops;
    Dynamics state;
    policy::Animation animation{};
    uint64_t requestedCount{};
public:
    template<class UnitFloat>
    bool spawn(std::span<Separation const> events,Settings const& settings,UnitFloat&& random,Limits limits={}) {
        if(events.empty() || events.size()>partCap || settings.mode!=Mode::BreakableBlood ||
           !settings.valid() || settings.jointBlood<=0.f || !limits.valid() || !limits.maxParticles) return false;
        Burst next;
        next.animation=limits.animation;
        for(size_t i=0;i<events.size();++i) {
            auto const anchor=events[i].position;
            if(!anchor.valid()) return false;
            float const u=float(random());
            if(!detail::unit(u)) return false;
            unsigned const amount=policy::breakCount(settings,unsigned(double(u)*12.));
            next.requestedCount+=amount;
            size_t const count=std::min<size_t>(amount,limits.maxParticles-next.drops.size());
            for(size_t j=0;j<count;++j) {
                Drop drop;
                drop.separation=i;
                if(!detail::sample(drop,anchor,limits,random)) return false;
                next.drops.push_back(drop);
            }
        }
        if(next.drops.empty()) return false;
        // ParticleSpawner queues the velocities after creating the rigid
        // bodies. Keep their draws separate from size, shade and lifetime.
        std::vector<Seed> seeds;
        seeds.reserve(next.drops.size());
        Rig rig;
        rig.bodies.reserve(next.drops.size());
        for(auto& drop:next.drops) {
            if(!detail::motion(drop,random)) return false;
            rig.bodies.push_back(seeds.size());
            seeds.push_back(drop.seed);
        }
        rig.roots=rig.bodies;
        if(!next.state.initialize(rig,seeds)) return false;
        *this=std::move(next);
        return true;
    }
    uint64_t requested() const {return requestedCount;}
    std::span<Drop const> particles() const {return drops;}
    bool expired() const {
        return std::none_of(drops.begin(),drops.end(),[](auto const& d){return d.remaining>0.f;});
    }
    template<class Scene> StepStats advance(double seconds,Scene& scene,debris::Dimension const& dimension={}) {
        if(expired()) return {};
        auto result=state.advance(seconds,scene,dimension,true);
        for(unsigned step=0;step<result.steps;++step)
            for(auto& drop:drops) if(drop.remaining>0.f) drop.remaining=policy::tick(drop.remaining,dynamics::dt);
        return result;
    }
    template<class Emit> bool draw(double alpha,Emit&& emit,uint32_t whiteTexture=0) const {
        if(!std::isfinite(alpha)) return false;
        for(size_t i=0;i<drops.size();++i) {
            auto const& drop=drops[i];
            if(drop.remaining<=0.f) continue;
            auto const pose=state.pose(i,alpha);
            if(!pose) return false;
            auto const fade=policy::appearance(drop.remaining,animation);
            double const half=drop.seed.size.x*fade.scale*.5;
            if(half<=1.e-10 || fade.alpha<=0.f) continue;
            Vec axis[3];
            for(int k=0;k<3;++k) axis[k]=pose->rotation.apply(dynamics::xyz[k]);
            for(int k=0;k<3;++k) for(double sign:{-1.,1.}) {
                auto const n=axis[k]*sign;
                auto const mid=pose->position+n*half;
                auto const x=axis[(k+1)%3]*half,y=axis[(k+2)%3]*(half*sign);
                // drawMob consumes ordered ABC, ACD and uses (B-A)x(A-D).
                mesh::Vertex const a{mid-x+y,n,0,0},b{mid+x+y,n,1,0},c{mid+x-y,n,1,1},d{mid-x-y,n,0,1};
                emit(mesh::Triangle{i,0,whiteTexture,{a,b,c}},drop.tint,fade.alpha);
                emit(mesh::Triangle{i,0,whiteTexture,{a,c,d}},drop.tint,fade.alpha);
            }
        }
        return true;
    }
};
} // namespace physics_pro::ragdoll::blood
