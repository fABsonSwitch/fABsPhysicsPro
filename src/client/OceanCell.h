#pragma once
#include "../OceanCell.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"

namespace physics_pro::ocean {
inline int sample(BlockSource& blocks,BlockPos const& pos) {
    return level<SharedTypes::v1_26_20::MaterialType>(blocks.getBlock(pos),
        [&]() -> Block const& { return blocks.getLiquidBlock(pos); });
}
}
