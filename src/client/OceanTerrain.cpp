#include "OceanTile.h"
#include "ll/api/memory/Hook.h"
#include "mc/client/renderer/block/BlockTessellator.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"
#include "nlohmann/json.hpp"
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace physics_pro {
namespace {
// Only a pack generated with the depth option understands this water channel.
// Arke owns the selection. Never write its configuration or change the pack.
bool selected(std::filesystem::path const& directory) {
    namespace fs = std::filesystem;
    constexpr std::string_view signature="fABsPhysicsPro/Bliss-depth-v1";
    try {
        auto const arke = directory.parent_path() / "arke";
        std::ifstream config(arke/"config.json");
        if (!config) return false;
        auto json = nlohmann::json::parse(config,nullptr,false);
        if (!json.is_object() || !json.value("enabled",false)) return false;
        auto const name = fs::u8path(json.at("shaderpack").get<std::string>());
        if (name.has_parent_path() || name.extension()!=".zip") return false;
        std::ifstream pack(arke/"shaderpacks"/name, std::ios::binary);
        if (!pack.seekg(-std::streamoff(signature.size()),std::ios::end)) return false;
        std::string tail(signature.size(),'\0');
        return pack.read(tail.data(),std::streamsize(tail.size())) && tail==signature;
    } catch (std::exception const&) {
        return false;
    }
}

using Mat=SharedTypes::v1_26_20::MaterialType;
int measure(BlockSource& source,int x,int y,int z) {
    if (!source.hasChunksAt(BlockPos{x,y,z},0,false)) return 0;
    auto type=[&](int p){return source.getBlock(BlockPos{x,p,z}).getMaterial().mType;};
    if (type(y)!=Mat::Water || type(y+1)!=Mat::Air) return 0;
    for (int i=1;i<32;++i)
        if(type(y-i)!=Mat::Water || (i>1 && type(y+i)!=Mat::Air)) return i;
    return 32;
}

bool installed{};
std::atomic_uint running{};
struct Pending {
    Pending() { ++running; }
    ~Pending() { --running; }
};
thread_local classic::OceanTile tile;

LL_TYPE_INSTANCE_HOOK(
    OceanTerrain, ll::memory::HookPriority::Normal, BlockTessellator,
    &BlockTessellator::tessellateInWorld, bool,
    Tessellator& tess, Block const& block, BlockPos const& pos, bool cached
) {
    Pending guard;
    constexpr int seaLayer=62;
    if (pos.y!=seaLayer || block.getMaterial().mType!=Mat::Water)
        return origin(tess,block,pos,cached);
    auto& data=tess.mMeshData.get();
    auto const count=data.mPositions->size();
    bool const result=origin(tess,block,pos,cached);
    auto const end=data.mPositions->size();
    if (end<=count || data.mColors->size()!=end || !mRegion) return result;
    tile.begin(reinterpret_cast<std::uintptr_t>(this),pos.x,pos.y,pos.z);
    for (auto i=count;i<end;++i) {
        auto const& vertex=(*data.mPositions)[i];
        // Bedrock stores terrain vertices relative to a 16-block section.
        constexpr float surfaceY=float(seaLayer&15)+8.f/9.f-0.001f;
        if (!(std::abs(vertex.y-surfaceY)<=0.03f && vertex.x>=0.f && vertex.x<=16.f &&
              vertex.z>=0.f && vertex.z<=16.f)) continue;
        int const dx=int(std::round(vertex.x))-(pos.x&15);
        int const dz=int(std::round(vertex.z))-(pos.z&15);
        if (dx<0 || dx>1 || dz<0 || dz>1) continue;
        int const depth=tile.clearance(pos.x+dx,pos.z+dz,[&](int x,int y,int z) {
            return measure(*mRegion,x,y,z);
        });
        // Bliss discards the original alpha when building the water tint.
        auto& color=(*data.mColors)[i];
        color=(color&0x00ffffffu)|((128u+unsigned(depth))<<24);
    }
    return result;
}
}

bool enableOceanTerrain(std::filesystem::path const& directory) {
    if (!installed && selected(directory)) installed=OceanTerrain::hook()>=0;
    return installed;
}
bool disableOceanTerrain() {
    if (installed && !OceanTerrain::unhook()) return false;
    installed=false;
    return !running.load();
}
}
