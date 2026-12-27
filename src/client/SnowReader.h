#pragma once
#include "SnowTracks.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/phys/AABB.h"

namespace physics_pro::snow_terrain {
// Callers check chunk availability and vertical bounds before entering.
// Use the same occupancy and material classification for tracks and meshes.
inline SnowSample readSnow(BlockSource& world,BlockPos const& pos,Block const& block,bool snowy) {
    auto const& name=block.getTypeName();
    int count=0;
    if(snowKind(name,snowy)==SnowKind::Layer) {
        AABB buffer{};
        auto const& shape=block.getBlockType().getVisualShape(block,buffer);
        count=layerCount(shape.max.y-shape.min.y);
    }
    return sampleSnowBlock(name,count,snowy,[&]()->std::string_view {
        if(pos.y+1>=world.getMaxHeight()) return {};
        auto const& above=world.getBlock(BlockPos{pos.x,pos.y+1,pos.z});
        return above.getTypeName();
    });
}
}
