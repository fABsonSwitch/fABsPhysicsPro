#include "client/CameraWater.h"
#include "Waterline.h"
#include "EntityWater.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "BoatPoseApi.h"
#include "BoatRegistry.h"
#include "mc/world/actor/ActorType.h"
#include "ll/api/memory/Hook.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"
#include <atomic>
#include <mutex>

namespace physics_pro {
namespace {
using Mat=SharedTypes::v1_26_20::MaterialType;
using namespace waterline;
struct Surface {
    classic::OceanMask mask;
    FppWaveStateV1 wave{};
    fft::Frame spectral{};
    ExportedOcean pack{};
    std::uintptr_t dimension{};
    int x{},z{},refresh{};
};
Surface surface;
EntityWater<> entities;
std::mutex guard;
std::atomic_bool installed{};
std::atomic_uint pending{};

Result immersion(Dimension* dim,Vec3 const& camera) {
    std::unique_lock lock(guard,std::try_to_lock);
    if(!lock || !dim || surface.dimension!=reinterpret_cast<std::uintptr_t>(dim) ||
       !(std::abs(camera.x-surface.x)<=8 && std::abs(camera.z-surface.z)<=8) ||
       !surface.mask.ready()) return {};
    auto const column=surface.mask.column(int(std::floor(camera.x)),int(std::floor(camera.z)));
    return sampleLayer({camera.x,camera.y,camera.z},surface.mask,column,
        fABsPhysicsPro_GetWaveApi(1),surface.wave,surface.pack.originX,surface.pack.originZ,surface.spectral);
}

LL_TYPE_INSTANCE_HOOK(
    OceanFog,ll::memory::HookPriority::Normal,LevelRendererPlayer,
    &LevelRendererPlayer::$setupFog,void,ScreenContext& screen,float sky
) {
    struct Frame {Frame(){++pending;} ~Frame(){--pending;}} frame;
    bool const wet=mCameraUnderWater, liquid=mCameraUnderLiquid;
    auto const result=immersion(mDimension,mCameraPos);
    if(!result.inRange || mCameraUnderPowderSnow || mCameraUnderLava ||
       (liquid && !wet) || wet==result.submerged) return origin(screen,sky);
    // Arke consumes these per-frame camera flags after the fog pass. Bedrock
    // recomputes both flags on the next frame. No actor state changes.
    mCameraUnderWater=result.submerged;
    mCameraUnderLiquid=result.submerged;
    origin(screen,sky);
}
}

void beginWaterActors(Dimension* dim,bool sticky) {
    entities.begin(reinterpret_cast<std::uintptr_t>(dim),sticky);
}
void observeWaterActor(Actor& actor) {
    if(!actor.hasRuntimeID() || !actor.isInWorld()) return;
    auto const type=actor.getEntityTypeId();
    if(type==ActorType::BoatRideable || type==ActorType::ChestBoatRideable ||
       (hasCustomBoats() && customBoat(actor.getTypeName()))) return;
    auto const feet=actor.getFeetPos();
    entities.observe(actor.getRuntimeID().rawID,immersion(&actor.getDimension(),feet));
}
void finishWaterActors() {entities.finish();}
float entityLift(Actor const& actor,float alpha) {
    if(!actor.isInWorld() || !(alpha>=0.f && alpha<=1.f)) return 0.f;
    auto const* root=&actor;
    unsigned depth=0;
    while(auto* next=root->getVehicle()) {
        if(++depth>16 || next==root || !next->isInWorld()) return 0.f;
        root=next;
    }
    if(!root->hasRuntimeID()) return 0.f;
    auto const id=root->getRuntimeID().rawID;
    auto const type=root->getEntityTypeId();
    if(type==ActorType::BoatRideable || type==ActorType::ChestBoatRideable ||
       (hasCustomBoats() && customBoat(root->getTypeName()))) {
        auto const* api=fABsPhysicsPro_GetBoatPoseApi(FPP_BOAT_POSE_ABI_V1);
        FppBoatPoseV1 pose{};
        return api && api->read(id,alpha,&pose)?float(pose.y_offset):0.f;
    }
    auto frame=entities.read(reinterpret_cast<std::uintptr_t>(&root->getDimension()),id);
    return frame?float(frame->heave.interpolated(alpha)):0.f;
}

bool debrisWave(Dimension& dim,double x,double y,double z,FppWaveSampleV1& sample) {
    std::unique_lock lock(guard,std::try_to_lock);
    if(!lock || surface.dimension!=reinterpret_cast<std::uintptr_t>(&dim) ||
       !(std::abs(x-surface.x)<=8 && std::abs(z-surface.z)<=8) || !surface.mask.ready()) return false;
    auto const column=surface.mask.column(int(std::floor(x)),int(std::floor(z)));
    auto const hit=waterline::sampleLayer({x,y,z},surface.mask,column,fABsPhysicsPro_GetWaveApi(1),
        surface.wave,surface.pack.originX,surface.pack.originZ,surface.spectral,&sample);
    return hit.inRange && sample.contact==FPP_WAVE_INSIDE;
}

double waterTargetOffset(Actor& player,float alpha) {
    if(!(alpha>=0.f && alpha<=1.f) || !player.isInWorld()) return 0.;
    auto* vehicle=player.getVehicle();
    auto& body=vehicle?*vehicle:player;
    if(!body.isInWorld()) return 0.;
    auto point=body.getInterpolatedPosition(alpha);
    point.y+=body.getFeetPos().y-body.getPosition().y;
    auto const result=immersion(&body.getDimension(),point);
    return result.inRange && std::isfinite(result.offset)?result.offset:0.;
}

void clearWaterCamera() {
    entities.clear();
    std::lock_guard lock(guard);
    surface={};
}

void updateWaterCamera(Dimension& dim,double x,double y,double z,
                       ExportedOcean const& pack,FppWaveStateV1 const& wave,fft::Frame const& spectral) {
    if(!pack.tickClock || !installed) return;
    if(!(std::abs(x)<30000001. && std::abs(z)<30000001. && std::abs(y)<4096.))
        return clearWaterCamera();
    int const ix=int(std::floor(x)),iz=int(std::floor(z)),iy=int(std::floor(y));
    auto& blocks=dim.getBlockSourceFromMainChunkSource();
    int const low=blocks.getMinHeight(),high=blocks.getMaxHeight();
    if (!blocks.hasChunksAt(BlockPos{ix,iy,iz},0,false)) return clearWaterCamera();
    auto type=[&](int a,int b,int c) {
        if(b<low) return Mat::Dirt;
        if(b>=high) return Mat::Air;
        return Mat(blocks.getBlock(BlockPos{a,b,c}).getMaterial().mType);
    };
    int layer=low-1;
    for(int d=0;d<=11 && layer<low;++d) {
        for(int p:{iy-d,iy+d}) {
            if(p>=low && p<high && type(ix,p,iz)==Mat::Water && type(ix,p+1,iz)==Mat::Air) {
                layer=p;
                break;
            }
        }
    }
    if(layer<low) return clearWaterCamera();
    auto read=[&](int a,int b,int c)->classic::OceanColumn {
        if(!blocks.hasChunksAt(BlockPos{a,b,c},0,false)) return {};
        auto const& cell=blocks.getBlock(BlockPos{a,b,c});
        if(cell.getMaterial().mType!=Mat::Water || cell.getData()!=0 || type(a,b+1,c)!=Mat::Air) return {};
        int depth=1,height=2;
        while(depth<32 && type(a,b-depth,c)==Mat::Water) ++depth;
        while(height<32 && type(a,b+height,c)==Mat::Air) ++height;
        return {std::min(depth,height),false,false,depth,height};
    };
    auto const world=reinterpret_cast<std::uintptr_t>(&dim);
    std::lock_guard lock(guard);
    if(surface.dimension!=world) surface={};
    surface.dimension=world;
    surface.x=ix; surface.z=iz;
    surface.pack=pack;
    surface.wave=wave;
    surface.spectral=spectral;
    auto& mask=surface.mask;
    if(mask.ready()) {
        // Refresh the local obstruction field without scanning the entire
        // volume every tick. The column directly below the player comes first.
        mask.invalidate(ix,iz);
        for(int i=0;i<64;++i) {
            int const n=surface.refresh;
            surface.refresh=(n+1)%(81*81);
            mask.invalidate(ix+n%81-40,iz+n/81-40);
        }
    }
    mask.update(ix,iz,layer,8,read,384);
}

bool enableWaterCamera() {
    if(!installed) installed=OceanFog::hook()>=0;
    return installed;
}
bool disableWaterCamera() {
    if(installed && !OceanFog::unhook()) return false;
    installed=false;
    if(pending.load()!=0) return false;
    clearWaterCamera();
    return true;
}
}
