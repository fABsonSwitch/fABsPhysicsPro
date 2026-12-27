#pragma once
#include <algorithm>
#include <string_view>

namespace physics_pro::ocean {
// Positive levels are water, zero is free space and negative levels stop waves.
// Most cells have only a primary layer. Defer the second lookup to porous blocks.
template<class Material, class BlockType, class Extra>
inline int level(BlockType const& block, Extra&& extra) {
    auto const& material=block.getMaterial();
    if(material.mType==Material::Air) return 0;
    auto water=[](auto const& liquid) {
        auto const data=liquid.getData();
        return data==0 ? 8 : 8-std::max(1,int(data&7));
    };
    if(material.mType==Material::Water) return water(block);
    if(material.mSolid || material.mLiquid) return -1;
    std::string_view const name=block.getTypeName();
    if(name=="minecraft:waterlily" || name=="minecraft:lily_pad" ||
       name=="waterlily" || name=="lily_pad") return -1;
    auto const& liquid=extra();
    return liquid.getMaterial().mType==Material::Water ? water(liquid) : 0;
}
}
