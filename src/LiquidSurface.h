#pragma once
#include "LiquidSolver.h"

namespace physics_pro::liquid {
struct DrawStats {
    bool ready{};
    uint32_t seen{},invalid{},distant{},surface{},interior{},thinned{},overBudget{},sent{};
};
struct DrawOptions {
    uint32_t budget=1024;
    float range=32.f,particleRadius=.075f;
};
inline uint32_t interiorThreshold(uint32_t arena) {
    return UINT32_MAX/(arena ? 1u+(arena-1u)/200000u : 1u);
}
inline bool validPoint(Vector p) {
    return std::abs(p.x)<=30000002. && std::abs(p.z)<=30000002. && std::abs(p.y)<=100002.;
}
inline double squaredDistance(Vector a,Vector b) {
    double const x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
    return x*x+y*y+z*z;
}
// One private one-tick billboard per selected instance. Quantize radius
// independently of position so close and distant views share a code.
struct Billboard {
    Vector origin;
    V delta;
    uint32_t radiusCode;
    uint32_t id;
};
inline Billboard billboard(Instance const& instance) {
    auto const p=instance.position;
    auto const q=validPoint(instance.previous) && squaredDistance(instance.previous,p)<=1.2*1.2 ?
        instance.previous : p;
    return {q,{float(p.x-q.x),float(p.y-q.y),float(p.z-q.z)},
            std::max(1u,uint32_t(instance.radius*2048.f+.5f)),instance.id};
}

class SurfaceFilter {
    static constexpr uint32_t hardLimit=4096;
    struct Entry {Instance instance; BlockKey key; int next; bool interior=false;};
    std::vector<Entry> entries;
    std::vector<int> buckets;
    size_t index(BlockKey k) const {return spatialHash(k)&(buckets.size()-1);}
    bool occupied(BlockKey k) const {
        for(auto i=buckets[index(k)];i>=0;i=entries[i].next)
            if(entries[i].key==k) return true;
        return false;
    }
public:
    // The producer stays on the owning tick thread. Do not retain pointers or
    // spans into the simulation. Empty frames do not touch the emit callback.
    template<class Producer,class Emit>
    DrawStats submit(Producer const& producer,Vector eye,DrawOptions options,Emit&& emit) {
        DrawStats stats{};
        if(!validPoint(eye) || !(options.range>0 && options.range<=128.f) ||
            !(options.particleRadius>=.025f && options.particleRadius<=.25f)) return stats;
        stats.ready=true;
        auto const width=double(options.particleRadius*2.689655f);
        entries.clear();
        producer.positions([&](Instance instance){
            ++stats.seen;
            auto const p=instance.position;
            if(!validPoint(p) || !(instance.radius>0.f && instance.radius<=.406f)) {++stats.invalid;return;}
            if(squaredDistance(p,eye)>options.range*options.range) {++stats.distant;return;}
            if(entries.size()>=hardLimit) {++stats.overBudget;return;}
            entries.push_back({instance,{int(std::floor(p.x/width)),int(std::floor(p.y/width)),
                                         int(std::floor(p.z/width))},-1});
        });
        if(entries.empty()) return stats;
        size_t n=64;
        while(n<entries.size()*4) n*=2;
        buckets.assign(n,-1);
        for(int i=int(entries.size())-1;i>=0;--i) {
            auto& item=entries[i];
            auto& slot=buckets[index(item.key)];
            item.next=slot;
            slot=i;
        }
        // The two-pass Java classifier prioritizes exposed cells. Within each
        // pass use stable input order for a bounded transport budget.
        for(auto& item:entries) {
            bool exterior=false;
            for(auto d:offsets) if(!occupied(plus(item.key,d))) {exterior=true;break;}
            if(exterior) ++stats.surface;
            else ++stats.interior;
            item.interior=!exterior;
        }
        auto const threshold=interiorThreshold(stats.seen);
        auto eligible=[threshold](Entry const& item){
            return !item.interior || threshold==UINT32_MAX || mixBits(item.instance.id)<=threshold;
        };
        if(threshold!=UINT32_MAX) for(auto const& item:entries) stats.thinned+=!eligible(item);
        for(int pass=0;pass<2;++pass) {
            auto const count=pass ? stats.interior-stats.thinned : stats.surface;
            auto const quota=std::min(count,options.budget-stats.sent);
            stats.overBudget+=count-quota;
            if(!quota) continue;
            // Midpoint stratification over the full pass, independent of frame
            // number. At 3072 -> 1024 take the middle element of every triple.
            uint32_t phase=count/2;
            for(auto const& item:entries) {
                if(int(item.interior)!=pass || !eligible(item)) continue;
                phase+=quota;
                if(phase<count) continue;
                phase-=count;
                emit(billboard(item.instance));
                ++stats.sent;
            }
        }
        return stats;
    }
};
}
