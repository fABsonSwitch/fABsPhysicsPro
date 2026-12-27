#include "client/SnowRenderer.h"
#include "SnowFaces.h"
#include "SnowUpdates.h"
#include "SnowTracks.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TessellatorQuadInfo.h"
#include "mc/client/renderer/block/BlockTessellator.h"
#include "mc/client/renderer/chunks/RenderChunkCoordinator.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/core_graphics/enums/PrimitiveMode.h"
#include "mc/deps/game_refs/StackRefResult.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include <atomic>
#include <memory>

namespace physics_pro {
namespace {
namespace st=snow_terrain;
struct Frame {
    uintptr_t dimension=0;
    uint64_t revision=0;
    st::Style style{};
    st::Snapshot tracks;
};
std::atomic<std::shared_ptr<Frame const>> current;
st::Changes changes;
st::Style config;
std::atomic_bool installed{};
bool cubeInstalled{};
std::atomic_uint pending{};
std::atomic_uint64_t seen{}, replaced{}, layoutSkipped{}, shapeSkipped{}, dataSkipped{}, regions{};
std::atomic_uint64_t mode{}, positions{}, count{}, indices{}, metadata{};

int readLayers(Block const& block,st::Style style) {
    auto const& name=block.getTypeName();
    if(name=="minecraft:snow_layer" || name=="snow_layer") {
        AABB buffer{};
        auto const& box=block.getBlockType().getVisualShape(block,buffer);
        return layerCount(box.max.y-box.min.y);
    }
    return st::layers(name,0,false,style);
}

struct Corner {
    glm::vec3 pos,normal;
    std::array<float,4> weights;
    size_t source,nearest;
};
using Corners=std::vector<Corner>;

bool collect(Corners& out,Frame const& frame,BlockSource& world,BlockPos pos,
             int layers,size_t begin,Tessellator& tess) {
    auto& data=*tess.mMeshData;
    auto const& vertices=*data.mPositions;
    st::SnowFaces faces;
    st::Cell const block{pos.x,pos.y,pos.z};
    glm::vec3 const local{pos.x&15,pos.y&15,pos.z&15};
    for(auto i=begin;i<vertices.size();i+=4) {
        st::Face f;
        for(int j=0;j<4;++j) {
            auto const p=vertices[i+j]-local;
            f.position[j]={p.x,p.y,p.z};
        }
        if(!faces.add(f,i-begin)) {++shapeSkipped;return false;}
    }
    if(!world.hasChunksAt(pos,1,false)) {++dataSkipped;return false;}
    int const low=world.getMinHeight(),high=world.getMaxHeight();
    auto read=[&](st::Cell p)->std::optional<st::Input>{
        if(p[1]<low || p[1]>=high) return st::Input{};
        int const n=p==block ? layers : readLayers(world.getBlock({p[0],p[1],p[2]}),frame.style);
        return st::Input{n,n?frame.tracks.find(p):nullptr};
    };
    auto emit=[&](st::Quad const& q) {
        // Preserve the game's face culling. A face absent from the stock block
        // has no trustworthy atlas, lighting or occlusion template.
        auto const* side=faces.select(q);
        if(!side) return;
        for(unsigned j=0;j<4;++j) {
            auto const& v=q[side->flip ? (4-j)%4 : j];
            auto p=v.position;
            for(int i=0;i<3;++i) p[i]-=block[i];
            auto const w=side->weights(p,frame.style.resolution());
            auto const near=size_t(std::max_element(w.begin(),w.end())-w.begin());
            out.push_back({local+glm::vec3{p[0],p[1],p[2]},
                           glm::vec3{v.normal[0],v.normal[1],v.normal[2]},w,side->source,side->source+near});
        }
    };
    if(!st::buildBlock(block,frame.style,read,emit,true) ||
       (out.empty() && !st::cleared(frame.tracks.find(block),block,frame.style.resolution(),layers))) {++shapeSkipped;return false;}
    return true;
}

bool supported(Tessellator& tess,size_t begin,size_t beforeCount,size_t beforeInfo) {
    auto& d=*tess.mMeshData;
    size_t const end=d.mPositions->size();
    mode=uint64_t(d.mMode);
    positions=end;
    count=tess.mCount;
    indices=d.mIndices->size();
    metadata=tess.mQuadInfoList->size();
    if(d.mMode!=mce::PrimitiveMode::QuadList || !d.mIndices->empty() || tess.mIndexPhase ||
       end<=begin || end-begin>24 || begin%4 || end%4 || !tess.mTessellating ||
       beforeCount!=begin || tess.mCount!=end || tess.mCurQuadVertex!=0) return false;
    if(tess.mBuildFaceData || !tess.mQuadInfoList->empty()) {
        if(beforeInfo!=begin/4 || tess.mQuadInfoList->size()!=end/4) return false;
    }
    auto fits=[&](auto const& values){return values.empty() || values.size()==end;};
    auto& uv=d.mTextureUVs;
    return uv[0]->size()==end && fits(*uv[1]) && fits(*uv[2]) && fits(*d.mColors) &&
        fits(*d.mNormals) && fits(*d.mTangents) && fits(*d.mBoneId0s) &&
        fits(*d.mPBRTextureIndices) && fits(*d.mMERS) && fits(*d.mGeoType);
}

// Validate and allocate all channel capacities before altering any lengths.
// Only the final block's own vertex range is retessellated.
bool replace(Tessellator& tess,size_t begin,Corners const& out) {
    auto& d=*tess.mMeshData;
    auto& uv=d.mTextureUVs;
    size_t const end=begin+out.size();
    if(end>65532 || (tess.mMaxVertexCount && end>tess.mMaxVertexCount)) return false;
    auto reserve=[](auto& channel,size_t length) {
        if(!channel.empty() && channel.capacity()<length)
            channel.reserve(std::max(length,channel.capacity()+channel.capacity()/2));
    };
    reserve(*d.mPositions,end);
    reserve(*d.mColors,end);
    reserve(*d.mNormals,end);
    reserve(*d.mTangents,end);
    reserve(*d.mBoneId0s,end);
    reserve(*d.mGeoType,end);
    reserve(*d.mMERS,end);
    reserve(*d.mPBRTextureIndices,end);
    for(auto& channel:uv) reserve(*channel,end);
    auto& info=*tess.mQuadInfoList;
    reserve(info,end/4);
    auto write=[&](auto& stream,auto const& transform) {
        if(stream.empty()) return;
        using T=typename std::remove_reference_t<decltype(stream)>::value_type;
        std::array<T,24> original{};
        std::copy(stream.begin()+begin,stream.end(),original.begin());
        stream.resize(end);
        for(size_t i=0;i<out.size();++i) stream[begin+i]=transform(original,out[i]);
    };
    auto nearest=[](auto const& source,Corner const& c){return source[c.nearest];};
    write(*d.mColors,nearest);
    write(*d.mTangents,nearest);
    write(*d.mBoneId0s,nearest);
    write(*d.mPBRTextureIndices,nearest);
    write(*d.mMERS,nearest);
    write(*d.mGeoType,nearest);
    write(*d.mNormals,[](auto const& source,Corner const& c){
        return glm::vec4{c.normal,source[c.nearest].w};
    });
    write(*uv[0],[](auto const& values,Corner const& c){
        glm::vec2 v{0.f,0.f};
        for(size_t i=0;i<4;++i) v+=values[c.source+i]*c.weights[i];
        return v;
    });
    write(*uv[1],nearest);
    write(*uv[2],nearest);
    if(!info.empty()) {
        std::array<TessellatorQuadInfo,6> originals{};
        std::copy(info.begin()+begin/4,info.end(),originals.begin());
        info.resize(end/4);
        for(size_t j=0;j<out.size();j+=4) {
            auto& item=info[(begin+j)/4];
            item=originals[out[j].source/4];
            auto const center=(out[j].pos+out[j+1].pos+out[j+2].pos+out[j+3].pos)*0.25f;
            *item.centroid=Vec3{center.x,center.y,center.z};
        }
    }
    auto& positionsOut=*d.mPositions;
    positionsOut.resize(end);
    auto& bounds=*d.mAABB;
    for(size_t j=0;j<out.size();++j) {
        auto const& p=out[j].pos;
        positionsOut[begin+j]=p;
        for(int i=0;i<3;++i) {
            bounds.first[i]=std::min(bounds.first[i],p[i]);
            bounds.second[i]=std::max(bounds.second[i],p[i]);
        }
    }
    tess.mCount=uint(end);
    return true;
}

thread_local bool insideSnow=false;
template<class Original>
bool drawSnow(BlockSource* mRegion,Tessellator& tess,Block const& block,BlockPos const& pos,Original original) {
    struct Scope {Scope(){++pending;} ~Scope(){--pending;}} scope;
    if(insideSnow) return original();
    auto const& name=block.getTypeName();
    if(!mRegion || (name!="minecraft:snow" && name!="snow" &&
       name!="minecraft:snow_layer" && name!="snow_layer" &&
       name!="minecraft:powder_snow" && name!="powder_snow")) return original();
    auto const frame=current.load();
    if(!frame || frame->dimension!=reinterpret_cast<uintptr_t>(&mRegion->getDimension()))
        return original();
    struct Nested {Nested(){insideSnow=true;} ~Nested(){insideSnow=false;}} nested;
    ++seen;
    size_t const begin=tess.mMeshData->mPositions->size();
    size_t const before=tess.mCount,info=tess.mQuadInfoList->size();
    bool const result=original();
    if(!result || tess.mMeshData->mPositions->size()==begin) return result;
    if(!supported(tess,begin,before,info)) {++layoutSkipped;return result;}
    static thread_local Corners out;
    out.clear();
    int const layers=readLayers(block,frame->style);
    if(layers && collect(out,*frame,*mRegion,pos,layers,begin,tess)) {
        if(replace(tess,begin,out)) ++replaced;
        else ++layoutSkipped;
    }
    return result;
}

LL_TYPE_INSTANCE_HOOK(
    SnowTerrainHook,ll::memory::HookPriority::Normal,BlockTessellator,
    &BlockTessellator::tessellateInWorld,bool,
    Tessellator& tess,Block const& block,BlockPos const& pos,bool cached
) {
    return drawSnow(mRegion,tess,block,pos,[&]{return origin(tess,block,pos,cached);});
}

// Chunk builders may submit ordinary cubes directly instead of using the
// generic dispatcher. Guard the nested case so a block is only meshed once.
LL_TYPE_INSTANCE_HOOK(
    SnowCubeHook,ll::memory::HookPriority::Normal,BlockTessellator,
    &BlockTessellator::tessellateBlockInWorld,bool,
    Tessellator& tess,Block const& block,BlockPos const& pos,std::bitset<6> const faces,
    AirAndSimpleBlockBits const* simple
) {
    return drawSnow(mRegion,tess,block,pos,[&]{return origin(tess,block,pos,faces,simple);});
}
}

bool enableSnowRenderer(st::Style style) {
    if(installed || !style.valid()) return false;
    config=style;
    if(!cubeInstalled) cubeInstalled=SnowCubeHook::hook()>=0;
    if(!cubeInstalled) return false;
    installed=SnowTerrainHook::hook()>=0;
    if(!installed && SnowCubeHook::unhook()) cubeInstalled=false;
    return installed;
}

void updateSnowRenderer(Dimension* dimension,Vector eye) {
    if(!installed) return;
    auto const old=current.load();
    if(!dimension || !validPosition(eye)) {
        current.store(nullptr);
        changes={};
        return;
    }
    auto const key=reinterpret_cast<uintptr_t>(dimension);
    bool const restart=!old || old->dimension!=key;
    auto const* api=fABsPhysicsPro_GetSnowApi(FPP_SNOW_ABI_V1);
    uint64_t revision=0;
    auto const n=api ? api->copy(nullptr,0,&revision) : 0u;
    if(restart || revision!=old->revision) {
        auto frame=std::make_shared<Frame>();
        frame->style=config;
        frame->dimension=key;
        std::vector<FppSnowBlockV1> records(n);
        if(n && api->copy(records.data(),n,&revision)!=n) return;
        if(!frame->tracks.assign(records)) return;
        frame->revision=revision;
        if(restart) {
            changes={};
            frame->tracks.diff({},changes);
            changes.touch({int(std::floor(eye.x)),int(std::floor(eye.y))-2,int(std::floor(eye.z))},true);
        } else frame->tracks.diff(old->tracks,changes);
        current.store(frame);
    }
    if(changes.pending()) {
        auto client=ll::service::getClientInstance();
        auto* renderer=client ? client->getLevelRenderer() : nullptr;
        if(!renderer) return;
        auto coordinator=renderer->getRenderChunkCoordinator(dimension->getDimensionId());
        if(!coordinator) return;
        changes.drain(4,[&](st::Region const& r){
            coordinator->_setDirty({r.low[0],r.low[1],r.low[2]},{r.high[0],r.high[1],r.high[2]},false,false,false);
            ++regions;
            return true;
        });
    }
}

bool disableSnowRenderer() {
    current.store(nullptr);
    if(installed && !SnowTerrainHook::unhook()) return false;
    installed=false;
    if(cubeInstalled && !SnowCubeHook::unhook()) return false;
    cubeInstalled=false;
    changes={};
    return pending.load()==0;
}
SnowRenderStats snowRendererStats() {
    return {seen.load(),replaced.load(),layoutSkipped.load(),shapeSkipped.load(),dataSkipped.load(),
        regions.load(), mode.load(),positions.load(),count.load(),indices.load(),metadata.load()};
}
}
