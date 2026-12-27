#pragma once
#include "LiquidFlowAudio.h"

namespace physics_pro::liquid {
// LiquidVoxelWorldBridge expands an inclusive, source-centered voxel volume.
// Bedrock queries that volume on demand without an asynchronous tile rebuild.
class CollisionRange {
    double seconds{};
    int range=24;
    std::array<BlockKey,256> retained{};
    size_t used{},cursor{};
    bool near(BlockKey a,BlockKey b) const {
        return std::abs(a.x-b.x)<=range && std::abs(a.y-b.y)<=vertical() && std::abs(a.z-b.z)<=range;
    }
public:
    int horizontal() const {return range;}
    int vertical() const {return std::min(32,range);}
    void drained() {used=cursor=0;}
    void clear() {drained();seconds=0.;range=24;}
    void advance(float dt,bool running,bool ready=true) {
        if(!running || !ready || range==64 || !(dt>0 && std::isfinite(dt))) return;
        seconds=std::min(40./24.,seconds+dt);
        int const target=24+int(std::floor(seconds*24.));
        range=std::min(64,((target+7)/8)*8);
    }
    void retire(BlockKey key) {
        if(!key.valid()) return;
        for(size_t i=0;i<used;++i) if(retained[i]==key) return;
        retained[cursor]=key;
        cursor=(cursor+1)%retained.size();
        used=std::min(used+1,retained.size());
    }
    bool contains(BlockKey key,std::span<BlockKey const> active) const {
        if(!key.valid()) return false;
        for(auto const& origin:active) if(origin.valid() && near(key,origin)) return true;
        for(size_t i=0;i<used;++i) if(near(key,retained[i])) return true;
        return false;
    }
};
}
