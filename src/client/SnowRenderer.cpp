#include "client/SnowRenderer.h"
#include "SnowFaces.h"
#include "SnowUpdates.h"
#include "SnowHalo.h"
#include "client/SnowReader.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TessellatorQuadInfo.h"
#include "mc/client/renderer/block/BlockTessellator.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "mc/client/renderer/block/TextureItem.h"
#include "mc/client/renderer/texture/TextureUVCoordinateSet.h"
#include "mc/client/renderer/chunks/RenderChunkCoordinator.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/core_graphics/enums/PrimitiveMode.h"
#include "mc/deps/game_refs/StackRefResult.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <set>

namespace physics_pro {
namespace {
namespace st=snow_terrain;
struct Frame {
    uintptr_t dimension=0;
    uint64_t revision=0;
    st::Style style{};
    st::SnowModulation density{0};
    st::Snapshot tracks;
    st::Point eye{};
    uint64_t generation{};
};
std::atomic<std::shared_ptr<Frame const>> current;
st::Changes changes;
// Mesh workers may finish after the camera moves. Queue at most one entry
// per section and sampled level, and recheck against the latest eye on drain.
std::array<std::atomic_uint64_t,4> detailSamples{},detailReduced{};
std::atomic_uint64_t closer{},farther{};
class SnowSections {
    std::mutex guard;
    uint64_t generation{};
    std::map<st::Cell,unsigned> samples;
    std::map<st::Cell,int> known;
public:
    uint64_t restart() {
        std::lock_guard lock(guard);
        known.clear();
        samples.clear();
        return ++generation;
    }
    void rendered(Frame const& frame,st::Cell section,int lod) {
        struct Last {uint64_t generation{};st::Cell section{};int lod=-1;};
        static thread_local Last last;
        if(last.generation==frame.generation && section==last.section && last.lod==lod) return;
        last={frame.generation,section,lod};
        std::lock_guard lock(guard);
        if(frame.generation==generation && samples.size()<16384) samples[section]|=1u<<lod;
    }
    void update(Frame const& frame,bool moved) {
        std::map<st::Cell,unsigned> incoming;
        {
            std::lock_guard lock(guard);
            incoming.swap(samples);
        }
        auto touch=[](st::Cell section) {
            for(auto& v:section) v=v*16+8;
            changes.touch(section);
        };
        if(moved) for(auto i=known.begin();i!=known.end();) {
            auto const& section=i->first;
            if(std::abs(section[0]*16.+8.-frame.eye[0])>1100. ||
               std::abs(section[2]*16.+8.-frame.eye[2])>1100.) {
                i=known.erase(i);
                continue;
            }
            int const lod=st::detailLevel(section,frame.eye,frame.style);
            if(lod!=i->second) {
                (lod<i->second ? closer : farther).fetch_add(1,std::memory_order_relaxed);
                touch(section);
                i->second=lod;
            }
            ++i;
        }
        for(auto const& [section,mask]:incoming) {
            int const lod=st::detailLevel(section,frame.eye,frame.style);
            if(mask!=(1u<<lod)) touch(section);
            if(known.size()<16384) known[section]=lod;
        }
    }
} snowSections;
st::Style config;
std::atomic_bool installed{};
bool cubeInstalled{};
std::atomic_uint pending{};
std::atomic_uint64_t haloEpoch{1},haloLookups{},haloMisses{};
std::atomic_uint64_t seen{}, replaced{}, layoutSkipped{}, shapeSkipped{}, dataSkipped{}, regions{};
std::atomic_uint64_t mode{}, positions{}, count{}, indices{}, metadata{};

struct Corner {
    glm::vec3 pos,normal;
    std::array<float,4> weights;
    size_t source,nearest;
    glm::vec2 supportUV{-1.f,-1.f};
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
    static thread_local auto storage=std::make_unique<st::HaloCache>();
    auto& halo=*storage;
    halo.begin(reinterpret_cast<uintptr_t>(&world),haloEpoch.load(std::memory_order_acquire),
               frame.generation,frame.revision);
    unsigned reads=0,misses=0;
    bool nearTrack=false;
    auto read=[&](st::Cell p)->std::optional<st::Input>{
        if(p[1]<low || p[1]>=high) return st::Input{};
        ++reads;
        auto input=halo.read(p,[&](st::Cell key) {
            ++misses;
            BlockPos const at{key[0],key[1],key[2]};
            int const n=key==block ? layers : st::readSnow(world,at,world.getBlock(at),frame.style.snowyGround).layers;
            return st::Input{n,n?frame.tracks.find(key):nullptr};
        });
        nearTrack|=input.track!=nullptr;
        return input;
    };
    auto emit=[&](st::Quad const& q) {
        unsigned wall=3;
        auto const* side=faces.select(q,nearTrack ? &wall : nullptr);
        if(!side) return;
        for(unsigned j=0;j<4;++j) {
            auto const& v=q[side->flip ? (4-j)%4 : j];
            auto p=v.position;
            for(int i=0;i<3;++i) p[i]-=block[i];
            auto uv=p;
            if(wall<3) uv[wall]=p[1];
            auto const w=side->weights(uv,frame.style.resolution());
            auto const near=size_t(std::max_element(w.begin(),w.end())-w.begin());
            out.push_back({local+glm::vec3{p[0],p[1],p[2]},
                           glm::vec3{v.normal[0],v.normal[1],v.normal[2]},w,side->source,side->source+near});
        }
    };
    auto const section=st::sectionForBlock(block);
    auto const lod=st::detailLevel(section,frame.eye,frame.style);
    snowSections.rendered(frame,section,lod);
    bool reduced=false;
    if(!st::buildBlock(block,frame.style,read,emit,true,lod,&frame.density,&reduced) ||
       (out.empty() && !st::cleared(frame.tracks.find(block),block,frame.style.resolution(),layers))) {++shapeSkipped;return false;}
    detailSamples[lod].fetch_add(1,std::memory_order_relaxed);
    if(reduced) detailReduced[lod].fetch_add(1,std::memory_order_relaxed);
    haloLookups.fetch_add(reads,std::memory_order_relaxed);
    haloMisses.fetch_add(misses,std::memory_order_relaxed);
    // The base block may have been omitted entirely at chunk build time.
    // Retain its top material when the silhouette shrinks. Use the existing
    // winding and per-corner light, never submit a second terrain draw.
    auto const& top=faces.sides[3];
    if(top.valid && pos.y>low && !faces.sides[2].valid) {
        BlockPos const below{pos.x,pos.y-1,pos.z};
        auto const& support=world.getBlock(below);
        if(!support.isAir() && !st::readSnow(world,below,support,frame.style.snowyGround).layers) {
            auto const& type=support.getBlockType();
            AABB bounds{};
            auto const& shape=type.getVisualShape(support,bounds);
            if(shape.min.x>0.001f || shape.min.z>0.001f || shape.max.x<.999f ||
               shape.max.z<.999f || shape.max.y<.999f) return true;
            auto graphics=BlockGraphics::getForBlock(support);
            auto const variant=type.getVariant(support);
            if(!graphics || variant<0 || graphics->mTextureItems->empty()) return true;
            auto const slot=graphics->mTextureItems->size()==1 ? 0u : unsigned(type.getMappedFace(1,support));
            if(slot>=graphics->mTextureItems->size()) return true;
            auto const& tile=graphics->getTexture(slot,variant);
            auto const first=out.size();
            out.resize(first+4);
            for(unsigned c=0;c<4;++c) {
                auto const j=top.corners[c];
                float const x=float(c>>1),z=float(c&1);
                std::array<float,4> weights{};
                weights[j]=1.f;
                out[first+j]={local+glm::vec3{x,0.f,z},glm::vec3{0.f,1.f,0.f},weights,
                    top.source,top.source+j,{std::lerp(float(tile._u0),float(tile._u1),x),
                                             std::lerp(float(tile._v0),float(tile._v1),z)}};
            }
        }
    }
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
        if(c.supportUV.x>=0.f) return c.supportUV;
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
    if(!mRegion || !st::snowCandidate(name,true)) return original();
    auto const frame=current.load();
    if(!frame || frame->dimension!=reinterpret_cast<uintptr_t>(&mRegion->getDimension()))
        return original();
    auto const sample=st::readSnow(*mRegion,pos,block,frame->style.snowyGround);
    if(!sample.layers) return original();
    struct Nested {Nested(){insideSnow=true;} ~Nested(){insideSnow=false;}} nested;
    ++seen;
    size_t const begin=tess.mMeshData->mPositions->size();
    size_t const before=tess.mCount,info=tess.mQuadInfoList->size();
    bool const result=original();
    if(!result || tess.mMeshData->mPositions->size()==begin) return result;
    if(!supported(tess,begin,before,info)) {++layoutSkipped;return result;}
    static thread_local Corners out;
    out.clear();
    int const layers=sample.layers;
    if(layers && collect(out,*frame,*mRegion,pos,layers,begin,tess)) {
        if(!replace(tess,begin,out)) {++layoutSkipped;return result;}
        ++replaced;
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

void invalidateSnowHalo() {haloEpoch.fetch_add(1,std::memory_order_release);}

void updateSnowRenderer(Dimension* dimension,Vector eye) {
    invalidateSnowHalo();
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
    st::Point const point{eye.x,eye.y,eye.z};
    bool const moved=restart || st::lodCameraCell(point,config)!=st::lodCameraCell(old->eye,config);
    if(moved || revision!=old->revision) {
        auto frame=std::make_shared<Frame>();
        frame->style=config;
        frame->density=st::SnowModulation(config.resolution());
        frame->eye=moved ? point : old->eye;
        frame->generation=restart ? snowSections.restart() : old->generation;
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
        snowSections.update(*frame,moved);
    } else snowSections.update(*old,false);
    if(changes.pending()) {
        auto client=ll::service::getClientInstance();
        auto* renderer=client ? client->getLevelRenderer() : nullptr;
        if(!renderer) return;
        auto coordinator=renderer->getRenderChunkCoordinator(dimension->getDimensionId());
        if(!coordinator) return;
        // Give one imprint per tick an immediate rebuild. Player work drains
        // first. Never spend this slot on the adjacent halo or LOD refreshes.
        bool requested=false;
        changes.drain(4,[&](st::Region const& r){
            bool const immediate=!requested && (r.work==st::Work::Player || r.work==st::Work::Track);
            requested|=immediate;
            coordinator->_setDirty({r.low[0],r.low[1],r.low[2]},{r.high[0],r.high[1],r.high[2]},immediate,false,false);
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
        regions.load(), mode.load(),positions.load(),count.load(),indices.load(),metadata.load(),haloLookups.load(),haloMisses.load(),
        {detailSamples[0].load(),detailSamples[1].load(),detailSamples[2].load(),detailSamples[3].load()},
        {detailReduced[0].load(),detailReduced[1].load(),detailReduced[2].load(),detailReduced[3].load()},
        closer.load(),farther.load()};
}
}
