#include "OceanTile.h"
#include "SurfaceClock.h"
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
bool selected(std::filesystem::path const& directory,ExportedOcean& ocean) {
    namespace fs = std::filesystem;
    constexpr std::string_view signature="fABsPhysicsPro/Bliss-depth-v1";
    try {
        auto const arke = directory.parent_path() / "arke";
        std::ifstream config(arke/"config.json");
        if (!config) return false;
        auto json = nlohmann::json::parse(config,nullptr,false);
        if (!json.is_object() || !json.value("enabled",false)) return false;
        auto const encoded = json.at("shaderpack").get<std::string>();
        auto const name = fs::path(std::u8string(encoded.begin(),encoded.end()));
        if (name.has_parent_path() || name.extension()!=".zip") return false;
        std::ifstream pack(arke/"shaderpacks"/name, std::ios::binary);
        if (!pack.seekg(-std::streamoff(signature.size()),std::ios::end)) return false;
        std::string tail(signature.size(),'\0');
        if (!pack.read(tail.data(),std::streamsize(tail.size()))) return false;
        if (tail==signature) return true;
        if (tail!="fABsPhysicsPro/Bliss-depth-v2") return false;
        std::int32_t coords[2]{};
        if (!pack.seekg(-std::streamoff(tail.size()+sizeof(coords)),std::ios::end) ||
            !pack.read(reinterpret_cast<char*>(coords),sizeof(coords))) return false;
        for (auto c:coords) if (c < -30000000 || c > 30000000) return false;
        ocean={true,coords[0],coords[1]};
        return true;
    } catch (std::exception const&) {
        return false;
    }
}

using Mat=SharedTypes::v1_26_20::MaterialType;
int measure(BlockSource& source,int x,int y,int z,int bottom,int top) {
    if (!source.hasChunksAt(BlockPos{x,y,z},0,false)) return 0;
    auto cell=[&](int p) -> Block const& {return source.getBlock(BlockPos{x,p,z});};
    auto const& water=cell(y);
    // A falling column or a sloping flow must not lift the next still face.
    if (water.getMaterial().mType!=Mat::Water || water.getData()!=0) return 0;
    return classic::columnClearance(y,bottom,top,
        [&](int p){return cell(p).getMaterial().mType==Mat::Water;},
        [&](int p){return cell(p).getMaterial().mType==Mat::Air;});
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
    if (block.getMaterial().mType!=Mat::Water)
        return origin(tess,block,pos,cached);
    auto& data=tess.mMeshData.get();
    auto const count=data.mPositions->size();
    bool const result=origin(tess,block,pos,cached);
    auto const end=data.mPositions->size();
    if (end<=count || data.mColors->size()!=end || !mRegion) return result;
    int bottom=0,top=0;
    bool started=false;
    for (auto i=count;i<end;++i) {
        auto const& vertex=(*data.mPositions)[i];
        // Bedrock stores terrain vertices relative to a 16-block section.
        float const surfaceY=float(pos.y&15)+8.f/9.f-0.001f;
        if (!(std::abs(vertex.y-surfaceY)<=0.03f && vertex.x>=0.f && vertex.x<=16.f &&
              vertex.z>=0.f && vertex.z<=16.f)) continue;
        int const dx=int(std::round(vertex.x))-(pos.x&15);
        int const dz=int(std::round(vertex.z))-(pos.z&15);
        if (dx<0 || dx>1 || dz<0 || dz>1) continue;
        if (!started) {
            tile.begin(reinterpret_cast<std::uintptr_t>(this),pos.x,pos.y,pos.z);
            bottom=mRegion->getMinHeight();
            top=mRegion->getMaxHeight();
            started=true;
        }
        int const depth=tile.clearance(pos.x+dx,pos.z+dz,[&](int x,int y,int z) {
            return measure(*mRegion,x,y,z,bottom,top);
        });
        // Bliss discards the original alpha when building the water tint.
        auto& color=(*data.mColors)[i];
        color=(color&0x00ffffffu)|((128u+unsigned(depth))<<24);
    }
    return result;
}
}

bool enableOceanTerrain(std::filesystem::path const& directory,ExportedOcean& ocean) {
    if (!installed && selected(directory,ocean)) installed=OceanTerrain::hook()>=0;
    if (!installed) ocean={};
    return installed;
}
bool disableOceanTerrain() {
    if (installed && !OceanTerrain::unhook()) return false;
    installed=false;
    return !running.load();
}
}
