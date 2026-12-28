#include "OceanTile.h"
#include "client/OceanCell.h"
#include "OceanTessellator.h"
#include "client/OceanSelection.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/block/BlockTessellator.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"
#include <atomic>
#include <cmath>
#include <filesystem>
#include <mutex>

namespace physics_pro {
namespace {
std::mutex selectionGuard;
std::filesystem::path modDir;
OceanSelection selection;
std::atomic_bool taggedWater{};

OceanChange pollSelection(ExportedOcean& ocean) {
    auto change=selection.poll(modDir,ocean,std::chrono::steady_clock::now());
    if(!change.report) return change;
    taggedWater.store(selection.active(),std::memory_order_release);
    auto& log=ll::mod::NativeMod::current()->getLogger();
    if(selection.active())
        log.info("{} water enabled for the selected Arke pack, ripple events {} ({})",
                 ocean.fftSide?"FFT":"Classic",ocean.ripples,selection.name());
    else log.info("Ocean terrain inactive: {} {}",selection.reason(),selection.name());
    return change;
}

using Mat=SharedTypes::v1_26_20::MaterialType;
int measure(BlockSource& source,int x,int y,int z,int bottom,int top) {
    if (!source.hasChunksAt(BlockPos{x,y,z},0,false)) return 0;
    auto cell=[&](int p) {return ocean::sample(source,BlockPos{x,p,z});};
    // A falling column or a sloping flow must not lift the next still face.
    if (cell(y)!=8) return 0;
    return classic::columnClearance(y,bottom,top,
        [&](int p){return cell(p)>0;},
        [&](int p){return cell(p)==0;});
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
    if (!taggedWater.load(std::memory_order_acquire) || block.getMaterial().mType!=Mat::Water)
        return origin(tess,block,pos,cached);
    auto& data=tess.mMeshData.get();
    auto const count=data.mPositions->size();
    size_t const beforeCount=tess.mCount,beforeInfo=tess.mQuadInfoList->size();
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
    if(result) subdivideOceanQuads(tess,count,pos,*mRegion,beforeCount,beforeInfo);
    return result;
}
}

bool enableOceanTerrain(std::filesystem::path const& directory,ExportedOcean& ocean) {
    std::lock_guard lock(selectionGuard);
    // Hook once during mod enable. A first-time Arke selection can arrive
    // after world entry. Never install or remove hooks from a render worker.
    if (!installed) installed=OceanTerrain::hook()>=0;
    if (!installed) {
        ocean={};
        ll::mod::NativeMod::current()->getLogger().warn("Ocean terrain hook unavailable");
        return false;
    }
    modDir=directory;
    selection={};
    pollSelection(ocean);
    return true;
}
OceanChange refreshOceanTerrain(ExportedOcean& ocean) {
    std::lock_guard lock(selectionGuard);
    return installed ? pollSelection(ocean) : OceanChange{};
}
bool disableOceanTerrain() {
    std::lock_guard lock(selectionGuard);
    taggedWater=false;
    if (installed && !OceanTerrain::unhook()) return false;
    installed=false;
    selection={};
    modDir.clear();
    return !running.load();
}
}
