#pragma once
#include "BannerPatterns.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/world/item/BannerItem.h"
#include "mc/world/item/ItemInstance.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/actor/BannerPattern.h"

namespace physics_pro::banners {
namespace motifs=cloth::banner::patterns;

// Level thread only. The drawing hook copies the appearance, never a block
// actor, item, registry pointer or image. Discard inconsistent snapshots.
inline std::unique_ptr<motifs::Design> readDesign(BlockSource& source,BlockPos pos,
        motifs::Signature const& sig,mce::TextureGroup& group) {
    if(!sig.count || sig.count>motifs::maxLayers || !source.hasChunksAt(pos,0,false))return {};
    auto const& block=source.getBlock(pos);
    auto const type=block.getTypeName();
    if(type!="minecraft:standing_banner" && type!="minecraft:wall_banner")return {};
    auto item=block.asItemInstance(source,pos,true);
    if(item.isNull())return {};
    auto layers=BannerItem::getPatternAndColorPairsFromItemStack(item);
    if(layers.size()!=sig.count)return {};
    std::array<unsigned,motifs::maxLayers> tiles{};
    for(size_t i=0;i<sig.count;++i) {
        auto const& [pattern,color]=layers[i];
        if(unsigned(pattern->mID)!=sig.ids[i] || unsigned(color)!=sig.dyes[i])return {};
        auto tile=motifs::tile(pattern->mName.get());
        if(!tile)tile=motifs::tile(pattern->mNameID.get());
        if(!tile)return {};
        tiles[i]=tile;
    }
    auto const location=ResourceLocation{Core::PathView("textures/entity/banner/banner")};
    auto image=group.getCachedImageOrLoadAsync(location);
    if(!image || image==&group.mMissingTexture.get())return {};
    auto const& desc=image->mImageDescription.get();
    auto const& bytes=image->mStorage.get();
    if(desc.mImageType!=cg::ImageType::Texture2D ||
       (desc.mTextureFormat!=mce::TextureFormat::R8g8b8a8Unorm &&
        desc.mTextureFormat!=mce::TextureFormat::R8g8b8a8UnormSrgb) || !bytes.data())return {};
    auto atlas=motifs::Atlas::read(desc.mWidth,desc.mHeight,{bytes.data(),bytes.size()});
    if(!atlas)return {};
    auto result=std::make_unique<motifs::Design>();
    if(!result->compose(sig,{tiles.data(),sig.count},*atlas))return {};
    return result;
}
}
