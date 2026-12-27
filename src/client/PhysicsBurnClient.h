#pragma once
#include "PhysicsBurn.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"

namespace physics_pro::combustion {
// Query only already loaded cells in this dimension on the client level tick.
struct HeatProbe {
    ::BlockSource& blocks;
    Heat operator()(int x,int y,int z) const {
        BlockPos const pos{x,y,z};
        if(y<blocks.getMinHeight() || y>=blocks.getMaxHeight() || !blocks.hasChunksAt(pos,0,false))
            return Heat::Clear;
        auto const& block=blocks.getBlock(pos);
        auto const& liquid=block.getMaterial().mLiquid ? block : blocks.getLiquidBlock(pos);
        if(liquid.getMaterial().mLiquid) return liquid.getMaterial().mSuperHot?Heat::Lava:Heat::Water;
        if(block.isAir()) return Heat::Clear;
        auto const kind=smoke::identify(block.getTypeName());
        return kind==smoke::Kind::Fire?Heat::Fire:kind==smoke::Kind::SoulFire?Heat::Soul:Heat::Clear;
    }
};
}
namespace physics_pro::ragdoll::native {
void collectRigFire(uintptr_t level,uintptr_t dimension,combustion::Session&,std::vector<smoke::Source>&,
                    combustion::HeatProbe&);
}
