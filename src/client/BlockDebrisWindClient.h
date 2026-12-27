#pragma once
#include "BlockDebrisWind.h"
#include "WindDomain.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/Weather.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"

namespace physics_pro::debris::wind {
// Read-only adapter. All game references are valid for the calling tick only.
class Reader {
    BlockSource* blocks{};
    WindDomain& field;
    std::optional<WeatherField> weather;
    int low{},high{};
public:
    Reader(LocalPlayer& player,::Dimension const* active,WeatherConfig const& config,WindDomain& domain)
        :field(domain) {
        auto& dim=player.getDimension();
        if(!config.windPhysics || &dim!=active || !player.getLevel().isClientSide() ||
           !dim.mHasWeather || !dim.mWeather.get()) return;
        auto const* current=dim.mWeather.get();
        weather=weatherField(config,current->mRainLevel,current->mLightningLevel,ThunderInput::Raw);
        if(!weather) return;
        blocks=&dim.getBlockSourceFromMainChunkSource();
        low=blocks->getMinHeight();high=blocks->getMaxHeight();
    }
    auto state() const {return weather;}
    uintptr_t dimension() const {return reinterpret_cast<uintptr_t>(blocks);}
    std::optional<WindColumn> column(int x,int z) const {
        BlockPos const at{x,low,z};
        if(!blocks || !blocks->hasChunksAt(at,0,false)) return {};
        return WindColumn{low,high,int(blocks->getHeightmapPos(at).y)};
    }
    std::optional<WindBlock> cell(int x,int y,int z) const {
        if(!blocks || y<low || y>=high) return {};
        auto const& block=blocks->getBlock(BlockPos{x,y,z});
        if(block.isAir() || block.getMaterial().mLiquid) return WindBlock{true};
        std::string_view const name=block.getTypeName();
        if(name.ends_with("_leaves") || name=="minecraft:leaves" || name=="minecraft:leaves2")
            return WindBlock{false,true};
        if(block.getBlockType().mIsOpaqueFullBlock) return WindBlock{false,false,true};
        return WindBlock{false,false,false,block.canProvideFullSupport(0),block.canProvideFullSupport(1)};
    }
    Vector direction(int x,int y,int z) {return field.direction(x,y,z);}
};

class Tick final : public Driver<Reader> {
public:
    Tick(LocalPlayer& player,::Dimension const* active,WeatherConfig const& config,
         WindDomain& domain,StepEvents& next)
        :Driver<Reader>(Reader{player,active,config,domain},next) {}
};
}
