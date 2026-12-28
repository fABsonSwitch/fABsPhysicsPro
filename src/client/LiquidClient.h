#pragma once
#include "LiquidSurface.h"
#include "LiquidParameters.h"
#include "LiquidUse.h"
#include "client/LiquidRuntime.h"

namespace physics_pro::liquid {
// Pass the raw UI values to Solver. Its backend clamps also apply to the
// render filter, which consumes the resulting solver.settings().radius.
inline Config clientConfig(Settings const& cfg) {
    Config config;
    config.amount=cfg.liquidComputeAmount;
    config.capacity=effectiveParticleLimit(cfg.cpuParticleBudget,cfg.liquidComputeMaxParticles);
    config.radius=cfg.liquidComputeParticleSize;
    config.viscosity=cfg.liquidComputeViscosity;
    config.friction=cfg.liquidComputeFriction;
    config.lifetime=cfg.particleLifetimeLiquids;
    config.variance=cfg.particleLifetimeVarianceLiquids;
    config.shrink=cfg.liquidComputeShrinkTime;
    return config;
}
inline std::optional<Hit> blockTarget(BlockKey key,unsigned face) {
    constexpr Outlet faces[]{Outlet::Down,Outlet::Up,Outlet::North,Outlet::South,Outlet::West,Outlet::East};
    if(face>=6 || !key.valid()) return {};
    return Hit{key,faces[face]};
}

struct ClientUseFrame {
    UseSample use{};
    bool native{},ambiguous{};
    std::array<Hit,LiquidUse::limit> hits{};
    unsigned count{};
    std::optional<Hit> target(unsigned i,std::optional<Hit> current) const {
        return i<count ? std::optional<Hit>(hits[i]) : current;
    }
};

// The same gesture can reach multiple GameMode methods. Prefer first-event
// useItemOn over startBuildBlock, never add their counts to the edge latch.
class ClientUse {
public:
    enum class Path { Air,Build,ItemOn };
private:
    struct Lane {
        std::array<Hit,LiquidUse::limit> hits{};
        unsigned count{};
        void push(Hit h) {
            if(count<hits.size()) hits[count++]=h;
            else count=LiquidUse::limit+1;
        }
    };
    std::mutex guard;
    LiquidUse latch;
    uintptr_t owner{},world{};
    Lane build{},item{};
    bool requested{};
    void discard() {requested=false;build.count=item.count=0;}
public:
    void event(int data,bool cancelled) {latch.event(data,cancelled);}
    void request(uintptr_t player,uintptr_t dimension,Path path,std::optional<Hit> hit={}) {
        std::lock_guard lock(guard);
        if(!player || !dimension || owner!=player || world!=dimension) return;
        requested=true;
        if(!hit || path==Path::Air || !hit->block.valid() || unsigned(hit->face)>=6) return;
        (path==Path::ItemOn?item:build).push(*hit);
    }
    ClientUseFrame sample(uintptr_t player,uintptr_t dimension,bool gameplay,bool interact) {
        std::lock_guard lock(guard);
        ClientUseFrame frame;
        frame.native=requested && gameplay && player==owner && dimension==world;
        frame.use=latch.sample(player,dimension,gameplay,interact,frame.native);
        owner=gameplay?player:0;
        world=gameplay?dimension:0;
        if(frame.native && !frame.use.blocked && (item.count || build.count)) {
            unsigned const expected=std::max(1u,frame.use.presses);
            auto const& lane=item.count==expected ? item : build;
            if(!frame.use.overflow && lane.count==expected) {
                frame.count=expected;
                std::copy_n(lane.hits.begin(),expected,frame.hits.begin());
            } else frame.ambiguous=true; // No reliable one-to-one correspondence.
        }
        discard();
        return frame;
    }
    void clear() {
        std::lock_guard lock(guard);
        latch.clear();
        owner=world=0;
        discard();
    }
};

template<class Secondary>
inline bool waterCell(bool primaryWater,bool air,Secondary&& secondaryWater) {
    return primaryWater || (!air && secondaryWater());
}

template<class Read>
inline Voxel boundaryVoxel(BlockKey key,Read&& query) {
    auto const kind=query(key);
    if(kind!=Voxel::Water) return kind;
    for(auto d:offsets) if(query(plus(key,d))!=Voxel::Water) return Voxel::Water;
    return Voxel::Empty;
}

// The solver advances twice per Bedrock tick. Join the two half-steps only
// across an exact shared endpoint. Indices can move and identities can recur.
class TickTrail {
    struct Link {Vector start,mid;uint32_t id;int next;};
    std::vector<int> heads;
    std::vector<Link> links;
    static constexpr size_t limit=maxCpuDroplets;
    size_t bucket(uint32_t id) const {return id&(heads.size()-1);}
public:
    void clear() {heads.clear();links.clear();}
    template<class Simulation> void capture(Simulation const& solver) {
        clear();
        auto const count=solver.data().size();
        if(!count || count>limit) return;
        size_t n=64;
        while(n<2*count) n*=2;
        heads.assign(n,-1);
        links.reserve(count);
        solver.positions([&](Instance const& p) {
            if(links.size()>=limit || !validPoint(p.previous) || !validPoint(p.position) ||
               squaredDistance(p.previous,p.position)>1.2*1.2) return;
            auto& head=heads[bucket(p.id)];
            links.push_back({p.previous,p.position,p.id,head});
            head=int(links.size()-1);
        });
    }
    Instance joined(Instance now) const {
        if(heads.empty() || !(now.radius>0) || !validPoint(now.position) || !validPoint(now.previous))
            return now;
        Link const* found=nullptr;
        unsigned tries=0;
        for(int i=heads[bucket(now.id)];i>=0;i=links[i].next) {
            if(++tries>16) return now;
            auto const& link=links[i];
            if(link.id!=now.id || squaredDistance(link.mid,now.previous)!=0.) continue;
            if(found) return now;
            found=&link;
        }
        if(!found || squaredDistance(found->start,now.position)>1.2*1.2) return now;
        auto const& a=found->start;
        auto const& b=now.position;
        Vector const center{(a.x+b.x)*.5,(a.y+b.y)*.5,(a.z+b.z)*.5};
        // Keep the final solver segment after a bounce or sharp projection.
        double const tolerance=.5*now.radius;
        if(squaredDistance(center,now.previous)<=tolerance*tolerance) now.previous=a;
        return now;
    }
};
}
