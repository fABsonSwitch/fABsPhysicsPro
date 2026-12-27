#pragma once
#include "SplashCollision.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/phys/AABB.h"
#include <vector>

namespace physics_pro::spray {
// Local to a single visible level tick. Use only on the game thread.
// The SDK fills its own result count, so reject excess shapes after querying.
class BlockQuery {
    BlockSource const& source;
    std::vector<AABB> shapes;
public:
    explicit BlockQuery(BlockSource const& blocks):source(blocks) {}
    template<class Add>
    bool operator()(Box const& bounds,Add&& add) {
        auto vec=[](Point const& p){return Vec3{float(p[0]),float(p[1]),float(p[2])};};
        AABB const area{vec(bounds.low),vec(bounds.high)};
        if(!source.hasChunksAt(area,false)) return false;
        shapes.clear();
        source.fetchAABBs(shapes,area,false);
        if(shapes.size()>maxShapes) return false;
        for(auto const& b:shapes) {
            if(!add(Box{{b.min.x,b.min.y,b.min.z},{b.max.x,b.max.y,b.max.z}})) return false;
        }
        return true;
    }
};
}
