#pragma once
#include "OceanQuadProbe.h"
#include "OceanQuadStreams.h"
#include "Wake.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/chunks/RenderChunkCoordinator.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/game_refs/StackRefResult.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/dimension/Dimension.h"
#include <mutex>

namespace physics_pro {
struct OceanSubdivisionStats { uint64_t eligible{}, replaced{}, added{}, skipped{}, dirty{}; };

namespace ocean_quad {
inline std::atomic_uint64_t eligible{},replaced{},added{},skipped{},dirty{};
inline std::atomic_uintptr_t activeDimension{};
inline std::mutex stateLock;
inline View cameraView{};
inline Tracker observed;

struct Build {
    Cell sectionMin{};
    uintptr_t dimension{},owner{};
    size_t previous{};
    View view{};
};
inline thread_local Build task;

inline View sample(uintptr_t key,Tessellator& tess,Cell origin,size_t begin) {
    auto owner=reinterpret_cast<uintptr_t>(&tess);
    if(task.dimension!=key || task.owner!=owner || task.sectionMin!=origin || task.previous>=begin) {
        std::lock_guard lock(stateLock);
        if(activeDimension.load()!=key) return {};
        task={origin,key,owner,begin,cameraView};
        observed.note(origin,cameraView);
    }
    task.previous=begin;
    return task.view;
}

}

inline void subdivideOceanQuads(Tessellator& tess,size_t begin,BlockPos const& pos,BlockSource& source,
                               size_t beforeCount,size_t beforeInfo) {
    namespace oq=ocean_quad;
    auto const target=oq::activeDimension.load();
    if(!target || target!=reinterpret_cast<uintptr_t>(&source.getDimension())) return;
    auto const& d=*tess.mMeshData;
    size_t const end=d.mPositions->size();
    if(!oq::aligned(tess,begin,end) || beforeCount!=begin ||
       !tess.mBuildFaceData || beforeInfo!=begin/4 || tess.mQuadInfoList->size()!=end/4 ||
       d.mTextureUVs[1]->size()!=end || !d.mTextureUVs[2]->empty() || !d.mNormals->empty() ||
       !d.mTangents->empty() || !d.mBoneId0s->empty() || !d.mMERS->empty() ||
       !d.mGeoType->empty() || !d.mPBRTextureIndices->empty()) {++oq::skipped;return;}
    auto const origin=oq::section(pos.x,pos.y,pos.z);
    std::array<oq::Candidate,2> plans;
    size_t num=0,extra=0;
    oq::View view{};
    for(size_t start=begin;start<end;start+=4) {
        int order=0;
        int const sign=oq::winding(tess,start,pos,order);
        if(!sign) continue;
        auto const& meta=(*tess.mQuadInfoList)[start/4];
        if(sign<0 || order!=1342 || meta.facing!=6 || meta.twoFace!=1) { ++oq::skipped;return; }
        ++oq::eligible;
        if(!view.usable()) view=oq::sample(target,tess,origin,begin);
        if(!oq::band(origin,view)) return;
        if(num==plans.size()) {++oq::skipped;return;}
        tessellation::Quad q;
        for(int j=0;j<4;++j) {
            auto const p=(*d.mPositions)[start+j];
            float const weight=std::max(0.f,(float((*d.mColors)[start+j]>>24)-130.f)/32.f);
            q[j]={{p.x,p.y,p.z},weight};
        }
        if(!plans[num].patch.build(oq::levels(q,origin,view))) continue;
        plans[num].source=start;
        extra+=4*(plans[num].patch.count-1);
        ++num;
    }
    if(!extra) return;
    if(!oq::replace(tess,plans.data(),num,extra)) { ++oq::skipped;return; }
    oq::replaced+=num;
    oq::added+=extra;
}

// Level tick only. Do not access camera or renderer objects in the workers.
inline void updateOceanSubdivision(Dimension* dimension,Vector eye,bool enabled,int distance=64) {
    namespace oq=ocean_quad;
    oq::View view{{eye.x,eye.y,eye.z},{enabled,distance}};
    uintptr_t const key=view.usable() ? reinterpret_cast<uintptr_t>(dimension) : 0;
    if(!key && !oq::activeDimension.load()) return;
    {
        std::lock_guard lock(oq::stateLock);
        if(key!=oq::activeDimension.load()) oq::observed.clear();
        oq::cameraView=view;
        oq::activeDimension.store(key);
    }
    if(!key) return;
    auto client=ll::service::getClientInstance();
    auto* renderer=client ? client->getLevelRenderer() : nullptr;
    if(!renderer) return;
    auto coordinator=renderer->getRenderChunkCoordinator(dimension->getDimensionId());
    if(!coordinator) return;
    std::array<oq::Cell,2> pending{};
    size_t count=0;
    {
        std::lock_guard lock(oq::stateLock);
        count=oq::observed.requests(view,pending);
    }
    auto& source=dimension->getBlockSourceFromMainChunkSource();
    for(size_t i=0;i<count;++i) {
        auto const& p=pending[i];
        BlockPos const low{p[0],p[1],p[2]};
        if(!source.hasChunksAt(low,0,false)) continue;
        coordinator->_setDirty(low,{p[0]+15,p[1]+15,p[2]+15},false,false,false);
        ++oq::dirty;
    }
}
inline OceanSubdivisionStats oceanSubdivisionStats() {
    namespace oq=ocean_quad;
    return {oq::eligible.load(),oq::replaced.load(),oq::added.load(),oq::skipped.load(),oq::dirty.load()};
}
}
