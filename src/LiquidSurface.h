#pragma once
#include "LiquidSolver.h"
#include "LiquidBudget.h"

namespace physics_pro::liquid {
struct DrawStats {
    bool ready{};
    uint32_t seen{},invalid{},distant{},surface{},interior{},thinned{},overBudget{},sent{};
};
struct DrawOptions {
    uint32_t budget=1024;
    float range=32.f,particleRadius=.075f;
    bool adaptive=false;
};
// Scale by nearby droplets only. The caller's budget remains a hard ceiling.
inline uint32_t surfaceBudget(uint32_t nearby) {
    return std::clamp(nearby/2u,1024u,2048u);
}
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

// Scope to one synchronous submission loop using the same variable map.
// Every valid radius is positive, so the first event always writes its value.
template<class T>
struct RadiusWrites {
    T previous{};
    bool changed(T value) {
        if(value==previous) return false;
        previous=value;
        return true;
    }
};

class SurfaceFilter {
    static constexpr uint32_t hardLimit=maxCpuDroplets;
    struct Entry {Instance instance; BlockKey key; int next; bool interior=false,first=false; unsigned char rank=0;};
    std::vector<Entry> entries;
    std::vector<int> buckets;
    std::vector<uint64_t> words;
    size_t index(BlockKey k) const {return spatialHash(k)&(buckets.size()-1);}
    bool occupied(BlockKey k) const {
        for(auto i=buckets[index(k)];i>=0;i=entries[i].next)
            if(entries[i].key==k) return true;
        return false;
    }
    // One-cell halo keeps every six-neighbor probe inside the bitmap.
    // Use exact integer coordinates and fall back to the hash for wide spans.
    bool classifyCompact(BlockKey lo,BlockKey hi,DrawStats& stats) {
        constexpr size_t maxBits=1u<<21;
        size_t const row=size_t(hi.x-lo.x)+3;
        size_t const plane=row*(size_t(hi.y-lo.y)+3);
        if(plane>maxBits) return false;
        size_t const volume=plane*(size_t(hi.z-lo.z)+3);
        if(volume>maxBits) return false;
        words.assign((volume+63)/64,0);
        for(auto& e:entries) {
            auto const k=e.key;
            size_t const pos=size_t(k.x-lo.x+1)+row*size_t(k.y-lo.y+1)+plane*size_t(k.z-lo.z+1);
            e.next=int(pos);
            words[pos>>6]|=uint64_t(1)<<(pos&63);
        }
        auto present=[&](size_t pos){return (words[pos>>6]>>(pos&63))&1u;};
        for(auto& e:entries) {
            size_t const i=size_t(e.next);
            e.interior=(present(i-1)&present(i+1)&present(i-row)&present(i+row)&
                        present(i-plane)&present(i+plane))!=0;
            stats.interior+=unsigned(e.interior);
        }
        stats.surface=uint32_t(entries.size())-stats.interior;
        return true;
    }
public:
    // The producer stays on the owning tick thread. Do not retain pointers or
    // spans into the simulation. Empty frames do not touch the emit callback.
    template<class Producer,class Emit>
    DrawStats submit(Producer const& producer,Vector eye,DrawOptions options,Emit&& emit) {
        return submitWithHistory(producer,eye,options,emit,[](Instance p){return p;});
    }
    // History changes only the interpolation origin. Defer the lookup until
    // a marker survives culling, the two passes and midpoint stratification.
    template<class Producer,class Emit,class History>
    DrawStats submitWithHistory(Producer const& producer,Vector eye,DrawOptions options,Emit&& emit,History&& history) {
        DrawStats stats{};
        if(!validPoint(eye) || !(options.range>0 && options.range<=128.f) ||
            !(options.particleRadius>=.025f && options.particleRadius<=.25f)) return stats;
        stats.ready=true;
        auto const width=double(options.particleRadius*2.689655f);
        entries.clear();
        BlockKey lo{INT32_MAX,INT32_MAX,INT32_MAX},hi{INT32_MIN,INT32_MIN,INT32_MIN};
        producer.positions([&](Instance instance){
            ++stats.seen;
            auto const p=instance.position;
            if(!validPoint(p) || !(instance.radius>0.f && instance.radius<=.406f)) {++stats.invalid;return;}
            if(squaredDistance(p,eye)>options.range*options.range) {++stats.distant;return;}
            if(entries.size()>=hardLimit) {++stats.overBudget;return;}
            entries.push_back({instance,{int(std::floor(p.x/width)),int(std::floor(p.y/width)),
                                         int(std::floor(p.z/width))},-1});
            auto const k=entries.back().key;
            lo={std::min(k.x,lo.x),std::min(k.y,lo.y),std::min(k.z,lo.z)};
            hi={std::max(k.x,hi.x),std::max(k.y,hi.y),std::max(k.z,hi.z)};
        });
        if(entries.empty()) return stats;
        if(options.adaptive) options.budget=std::min(options.budget,surfaceBudget(uint32_t(entries.size())));
        bool const compact=classifyCompact(lo,hi,stats);
        if(!compact) {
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
        }
        auto const threshold=interiorThreshold(stats.seen);
        auto eligible=[threshold](Entry const& item){
            return !item.interior || threshold==UINT32_MAX || mixBits(item.instance.id)<=threshold;
        };
        if(threshold!=UINT32_MAX) for(auto const& item:entries) stats.thinned+=!eligible(item);
        for(int pass=0;pass<2;++pass) {
            auto const count=pass ? stats.interior-stats.thinned : stats.surface;
            auto const quota=std::min(count,std::min(options.budget,maxParticleDraws)-stats.sent);
            stats.overBudget+=count-quota;
            if(!quota) continue;
            // Cover distinct surface cells before spending more markers on
            // overlapping caps. The occupancy map is dead after classification.
            uint32_t cells=0;
            if(compact && pass==0 && quota<count) {
                float const fullRadius=options.particleRadius*1.62f;
                for(bool shrinking:{false,true})for(auto& item:entries) {
                    if(item.interior || (item.instance.radius<fullRadius)!=shrinking)continue;
                    auto& word=words[size_t(item.next)>>6];
                    auto bit=uint64_t(1)<<(item.next&63);
                    if(!(word&bit))continue;
                    word&=~bit;
                    ++cells;
                    item.first=true;
                }
            }
            // Select by stable cell or particle identity. Inserting a new
            // particle must not shift every subsequent marker in the stream.
            bool const uniqueOnly=cells>=quota;
            uint32_t remaining=uniqueOnly?quota:quota-cells,cut=0;
            if(cells>1) {
                uint32_t bins[256]{};
                for(auto& item:entries) {
                    if(item.interior || item.first!=uniqueOnly)continue;
                    auto const key=uniqueOnly?spatialHash(item.key):item.instance.id;
                    item.rank=static_cast<unsigned char>(mixBits(key)>>24);
                    ++bins[item.rank];
                }
                while(cut<255 && bins[cut]<remaining)remaining-=bins[cut++];
            }
            uint32_t phase=count/2;
            for(auto const& item:entries) {
                if(int(item.interior)!=pass || !eligible(item)) continue;
                if(cells>1) {
                    if(item.first!=uniqueOnly) {
                        if(uniqueOnly)continue;
                    } else {
                        if(item.rank>cut || (item.rank==cut && !remaining))continue;
                        if(item.rank==cut)--remaining;
                    }
                } else {
                    phase+=quota;
                    if(phase<count)continue;
                    phase-=count;
                }
                emit(billboard(history(item.instance)));
                ++stats.sent;
            }
        }
        return stats;
    }
};
}
