#include "client/Vegetation.h"
#include "BlockScanCache.h"
#include "VegetationMesh.h"
#include "PackBlockModel.h"
#include "client/HardwareClient.h"
#include "DynamicBlockConfig.h"
#include "DynamicBlockCapture.h"
#include "client/BlockDebrisClient.h"
#include "client/BlockDebrisWindClient.h"
#include "client/BlockDebrisParticles.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TessellatorQuadInfo.h"
#include "mc/client/renderer/actor/ItemRenderer.h"
#include "mc/client/renderer/block/BlockTessellator.h"
#include "mc/client/renderer/block/tessellation_pipeline/client_block_pipeline/Description.h"
#include "mc/client/renderer/block/tessellation_pipeline/client_block_pipeline/ISchematicsMapper.h"
#include "mc/client/renderer/block/tessellation_pipeline/client_block_pipeline/Inputs.h"
#include "mc/client/renderer/block/tessellation_pipeline/client_block_pipeline/PipelineError.h"
#include "mc/client/renderer/block/tessellation_pipeline/client_block_pipeline/Step.h"
#include "mc/client/renderer/block/tessellation_pipeline/client_block_pipeline/StepResult.h"
#include "mc/client/renderer/block/tessellation_pipeline/helper/client_block_pipeline/BlockLookupData.h"
#include "mc/client/renderer/block/tessellation_pipeline/helper/client_block_pipeline/CustomGeometryBlock.h"
#include "mc/client/renderer/block/tessellation_pipeline/helper/client_block_pipeline/CustomGeometryBox.h"
#include "mc/client/renderer/block/tessellation_pipeline/helper/client_block_pipeline/CustomGeometryFace.h"
#include "mc/client/renderer/block/tessellation_pipeline/helper/client_block_pipeline/NamedMeshStreams.h"
#include "mc/client/renderer/block/tessellation_pipeline/helper/client_block_pipeline/SimpleMesh.h"
#include "mc/client/renderer/chunks/RenderChunkBuilder.h"
#include "mc/client/renderer/chunks/RenderChunkCoordinator.h"
#include "mc/client/renderer/chunks/RenderChunkGeometry.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/core_graphics/enums/PrimitiveMode.h"
#include "mc/deps/game_refs/StackRefResult.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/world/actor/ActorCategory.h"
#include "mc/world/level/chunk/ChunkViewSource.h"
#include "mc/world/level/block/VanillaStates.h"
#include "mc/world/level/block/states/BlockStateVariant.h"
#include <any>
#include <atomic>
#include <chrono>
#include <set>

namespace physics_pro::vegetation {
namespace {
namespace db=dynamic_blocks;
namespace native=debris::native;
namespace particles=debris::particles;
struct Requests {
    uintptr_t dimension{};
    std::map<Key,std::shared_ptr<Slot>> cells;
};
struct Frame {
    uintptr_t level{};
    uint64_t tick{};
    std::weak_ptr<ActorResourceDefinition> resource;
    std::vector<Sample> samples;
    unsigned chainParts{},lanternParts{};
    std::atomic_int result{};
};
std::atomic<std::shared_ptr<Requests const>> requests;
std::atomic<std::shared_ptr<Frame>> latest;
std::atomic_bool enabled{};
std::atomic<std::shared_ptr<db::Catalog const>> breakRules;
std::atomic_uint64_t excludedBreaks{};
db::CaptureLedger ledger;
std::pair<size_t,size_t> captureStates; // last world, for the shutdown report
std::atomic_uint inFlight{};
std::atomic_uint64_t captures{},layouts{},unsupported{},hidden{},submitted{},failed{},drawn{},observed{};
std::atomic_uint64_t fixtureCalls{},fixtureCaptured{},fixtureHidden{},chainDrawn{},lanternDrawn{};
bool installed{};
struct InFlight {InFlight(){++inFlight;} ~InFlight(){--inFlight;}};
BlockPos at(Cell p) {return {p.x,p.y,p.z};}
uint64_t state(Block const& block) {return block.mSerializationIdHash;}

bool layout(Tessellator& tess,size_t start,size_t count,size_t metadata) {
    auto const& d=*tess.mMeshData;
    size_t const n=d.mPositions->size();
    if(d.mMode!=mce::PrimitiveMode::QuadList || !d.mIndices->empty() || tess.mIndexPhase ||
       !tess.mTessellating || n<=start || n-start>4*maxFaces || n%4 || start%4 ||
       count!=start || tess.mCount!=n || tess.mCurQuadVertex!=0) return false;
    if((tess.mBuildFaceData || !tess.mQuadInfoList->empty() || metadata) &&
       (metadata!=start/4 || tess.mQuadInfoList->size()!=n/4)) return false;
    auto fits=[&](auto const& channel){return channel.empty() || channel.size()==n;};
    auto const& uv=d.mTextureUVs;
    return uv[0]->size()==n && fits(*uv[1]) && fits(*uv[2]) && fits(*d.mColors) && fits(*d.mNormals) &&
        fits(*d.mTangents) && fits(*d.mBoneId0s) && fits(*d.mPBRTextureIndices) && fits(*d.mMERS) && fits(*d.mGeoType);
}
// This removes only the just-appended range. Section bounds remain conservative.
void trim(Tessellator& tess,size_t start,size_t metadata) {
    auto& data=*tess.mMeshData;
    auto truncate=[&](auto& v) {if(!v.empty()) v.resize(start);};
    truncate(*data.mPositions);truncate(*data.mColors);truncate(*data.mNormals);
    truncate(*data.mTangents);truncate(*data.mBoneId0s);truncate(*data.mPBRTextureIndices);
    truncate(*data.mMERS);truncate(*data.mGeoType);
    for(auto& uv:data.mTextureUVs) truncate(*uv);
    tess.mQuadInfoList->resize(metadata);
    tess.mCount=uint(start);
}
LL_TYPE_INSTANCE_HOOK(VegetationPass,ll::memory::HookPriority::Normal,BlockTessellator,
    &BlockTessellator::tessellateInWorld,bool,Tessellator& tess,Block const& block,BlockPos const& pos,bool cached) {
    InFlight guard;
    auto const view=requests.load();
    if(!view || !mRegion) return origin(tess,block,pos,cached);
    auto found=view->cells.find({pos.x,pos.y,pos.z});
    if(found==view->cells.end() || view->dimension!=reinterpret_cast<uintptr_t>(&mRegion->getDimension()) ||
       !found->second->accepts(state(block))) return origin(tess,block,pos,cached);
    auto const& slot=found->second;
    // A proved hinge can keep its original mesh through either open state.
    // Match only the two exact permutations, never an unrelated replacement.
    if(slot->covers(state(block)) || (slot->kind==Fixture::None && slot->conceals(state(block)))) {++hidden;return true;}
    if(slot->state!=state(block)) return origin(tess,block,pos,cached);
    ++observed;
    if(slot->kind!=Fixture::None) ++fixtureCalls;
    auto& d=*tess.mMeshData;
    size_t const start=d.mPositions->size(),count=tess.mCount,metadata=tess.mQuadInfoList->size();
    bool const ok=origin(tess,block,pos,cached);
    if(!ok || d.mPositions->size()==start) return ok;
    bool const trimmable=layout(tess,start,count,metadata);
    auto const end=d.mPositions->size();
    // Auxiliary channels differ between terrain passes. Reading the new
    // quads needs only position, colour and UV. Never truncate an unfamiliar
    // layout, and never invalidate a good model on a secondary pass.
    if(end<start || end-start>maxFaces*4 || (end-start)%4 || d.mTextureUVs[0]->size()!=end ||
       (!d.mColors->empty() && d.mColors->size()!=end)) {
        ++layouts;
        return ok;
    }
    try {
        std::array<Vertex,maxFaces*4> vertices{};
        for(size_t i=start;i<d.mPositions->size();++i) {
            auto const p=(*d.mPositions)[i];
            auto const uv=(*d.mTextureUVs[0])[i];
            vertices[i-start]={{double(p.x)-(pos.x&15),double(p.y)-(pos.y&15),double(p.z)-(pos.z&15)},
                                {uv.x,uv.y},d.mColors->empty()?0xffffffffu:(*d.mColors)[i]};
        }
        auto mesh=capture(std::span{vertices}.first(d.mPositions->size()-start));
        if(mesh) {
            ++captures;
            if(slot->kind!=Fixture::None) ++fixtureCaptured;
        } else ++unsupported;
        if(mesh && slot->observe(state(block),std::move(mesh)) && trimmable) {
            trim(tess,start,metadata);
            ++hidden;
            if(slot->kind!=Fixture::None) ++fixtureHidden;
            // The dispatcher did handle this state. Preserve its success flag
            // even though the live batch now supplies the captured vertices.
            return ok;
        }
    } catch(std::exception const&) {++unsupported;slot->observe(state(block),{});}
    return ok;
}

#include "client/PackBlockPass.h"

struct Scene {
    native::Terrain::View terrain;
    debris::wind::Reader air;
    WindShelter<256> shelter;
    std::vector<vines::MovingBox> actors;
    vines::Box own{{},{}};
    unsigned windy{},wet{},collisions{},reads{};
    Scene(native::Terrain& storage,LocalPlayer& player,Dimension& dim,WeatherConfig const& weather,
          WindDomain& field,std::span<Actor* const> list)
        :terrain(storage.begin(dim.getBlockSourceFromMainChunkSource())),air(player,&dim,weather,field) {
        terrain.ocean=&dim;
        shelter.begin(air.dimension(),0,0,0);
        auto add=[&](Actor& a) {
            auto box=native::bounds(a.getAABB());
            auto const from=a.getInterpolatedPosition(0.f),now=a.getPosition();
            Vec const velocity{(now.x-from.x)*20.,(now.y-from.y)*20.,(now.z-from.z)*20.};
            if(box.valid() && velocity.sq()<10000.) actors.push_back({box,velocity});
        };
        if(!player.isSpectator()) add(player);
        for(auto* actor:list) {
            if(actors.size()>=96) break;
            if(actor && actor!=&player && actor->isAlive() && &actor->getDimension()==&dim &&
               (actor->isPlayer() || actor->hasCategory(ActorCategory::Mob)) &&
               !(actor->isPlayer() && actor->isSpectator())) add(*actor);
        }
    }
    vines::Wind wind(Vec p) {
        auto weather=air.state();
        if(!weather || weather->physicalStrength<=.001f || !native::position(p)) return {};
        int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
        auto height=shelter.height(x,z,[&](int i,int k){return air.column(i,k);},
            [&](int i,int j,int k)->std::optional<WindBlock>{if(++reads>4096)return {};return air.cell(i,j,k);});
        if(!height || y<*height) return {};
        ++windy;
        return {air.direction(x,y,z),weather->physicalStrength};
    }
    debris::Fluid fluid(Vec p) {
        auto sample=terrain.fluid(p);
        if(sample.wave?sample.wave->y>=0.:sample.wet) ++wet;
        return sample;
    }
    template<class Emit> bool visit(vines::Box box,Emit emit) {
        if(!terrain.visit(box,[&](vines::Box obstacle){
            auto c=obstacle.center();
            if(own.valid() && c.x>=own.min.x && c.x<own.max.x && c.z>=own.min.z && c.z<own.max.z &&
               c.y>=own.min.y && c.y<own.max.y) return;
            emit(obstacle);
        })) return false;
        for(auto const& a:actors) {
            auto const& b=a.bounds;
            if(b.min.x>box.max.x || b.max.x<box.min.x || b.min.y>box.max.y || b.max.y<box.min.y ||
               b.min.z>box.max.z || b.max.z<box.min.z) continue;
            emit(a);++collisions;
        }
        return true;
    }
};

struct Part {
    Cell cell;
    std::shared_ptr<Slot> slot;
    Model model;
};
struct Stem {
    vines::Chain chain;
    db::Rule const* rule{};
    std::vector<Part> parts; // bottom to top
    uint64_t first{};
    Receipt receipt;
    bool reported{};
    size_t faces{};
    std::optional<uint64_t> trial; // bottom state of a pack block column
    bool complete() const {return chain.size()==parts.size() && !parts.empty();}
    bool bind() {
        bool change=!complete();
        std::array<Model,maxColumn> models;
        if(parts.size()>models.size()) return false;
        for(size_t i=0;i<parts.size();++i) {
            models[i]=parts[i].slot->read();
            if(!models[i]) return false;
            if(parts[i].model!=models[i]) change=true;
        }
        if(!change) return true;
        db::VineBinding binding(*rule);
        std::vector<vines::Block> blocks;
        size_t total=0;
        blocks.reserve(parts.size());
        for(size_t i=0;i<parts.size();++i) {
            total+=models[i]->quads.size()*(parts[i].slot->kind==Fixture::None?1:2);
            blocks.push_back(binding.segment(parts[i].cell,models[i]->center,models[i]->size,uint32_t(i)));
        }
        if(!chain.initialize(blocks,binding.rules)) return false;
        receipt={};
        faces=total;
        for(size_t i=0;i<parts.size();++i) parts[i].model=std::move(models[i]);
        return true;
    }
    void publish(Frame& frame,BlockSource& source) {
        auto const look=chain.appearance();
        if(!look.drawable()) return;
        for(size_t i=0;i<chain.size();++i) {
            auto const& p=parts[chain.block(i)->model];
            auto const brightness=source.getBrightnessPair(at(p.cell));
            frame.chainParts+=p.slot->kind==Fixture::Chain;
            frame.lanternParts+=p.slot->kind==Fixture::Lantern;
            frame.samples.push_back({p.model,*chain.pose(i,0.),*chain.pose(i),look.scale,look.alpha,
                                    brightness.sky->mValue,blockLight(brightness.block->mValue,p.slot->emission),p.slot->kind!=Fixture::None});
        }
        receipt.sent=frame.tick;
    }
};
struct Candidate {
    Cell bottom{};
    int top{};
    uint64_t seen{},retry{};
    CaptureRetry capture;
    std::optional<uint64_t> trial;
    bool needsModel{};
    double distance{};
    vines::Box box() const {
        Vec high=bottom.position()+Vec{1,1,1};
        high.y=top+1.;
        return {bottom.position(),high};
    }
};
struct Counters {
    uint64_t ticks{},probes{},selected{},cuts{},rebuilds{},declined{},steps{},wind{},wet{},actorTests{},contacts{},errors{};
    size_t peak{};
    uint64_t micros{},peakMicros{},shared{};
    uint64_t chains{},lanterns{},fixtureCuts{},fixtureContacts{},rechecks{};
} stats;
struct Motion {
    uint64_t columns{},wet{},wind{},overlap{};
    double anchorSq{},tipSq{};
};
std::map<std::string,Motion> confirmedTypes;
bool measureMotion{};
struct World {
    db::Catalog rules;
    hardware::client::Runtime fixtures;
    native::Terrain terrain;
    uintptr_t level{},dimension{};
    uint64_t age{};
    std::map<Key,Candidate> candidates;
    std::map<Key,Stem> live;
    std::vector<Candidate*> sorted;
    std::vector<Stem*> nearest;
    std::vector<Stem> loose,pending;
    std::set<Key> dirty,restore;
    std::set<std::pair<int,int>> recheck;
    Discovery discovery;
    uint32_t seed=0x271ac5bu;
    void touch(Cell p) {dirty.insert(section(p));}
    void fallback(Cell p) {
        auto const region=section(p);
        dirty.erase(region);
        restore.insert(region);
    }
    void retire(Stem& s) {
        for(auto& p:s.parts) if(p.slot->retire()) fallback(p.cell);
    }
    void drain(Dimension& dim,size_t count) {
        if(dirty.empty() && restore.empty()) return;
        auto client=ll::service::getClientInstance();
        auto* renderer=client?client->getLevelRenderer():nullptr;
        if(!renderer) return;
        auto coordinator=renderer->getRenderChunkCoordinator(dim.getDimensionId());
        if(!coordinator) return;
        while(count-- && (!restore.empty() || !dirty.empty())) {
            auto const k=restore.empty()?*dirty.begin():*restore.begin();
            BlockPos const lo{k[0]*16,k[1]*16,k[2]*16};
            coordinator->_setDirty(lo,{lo.x+15,lo.y+15,lo.z+15},false,false,false);
            restore.erase(k);
            dirty.erase(k);
            ++stats.rebuilds;
        }
    }
    void clear() {
        fixtures.clear(*this);
        terrainTiles.store({});
        requests.store({});
        latest.store({});
        if(ledger.supported()+ledger.waiting()) captureStates={ledger.supported(),ledger.waiting()};
        ledger.clear();
        for(auto& [k,s]:live) retire(s);
        auto client=ll::service::getClientInstance();
        auto* owner=client?client->getLocalPlayer():nullptr;
        if(owner && reinterpret_cast<uintptr_t>(&owner->getDimension())==dimension)
            drain(owner->getDimension(),dirty.size()+restore.size());
        sorted.clear();nearest.clear();
        candidates.clear();live.clear();loose.clear();pending.clear();dirty.clear();restore.clear();recheck.clear();
        level=dimension=age=0;
        discovery={};
    }
    db::Rule const* lookup(Block const& block) const {return lookupState(rules,block);}
    static db::Rule const* lookupState(db::Catalog const& table,Block const& block) {
        if(block.isAir() || block.getMaterial().mLiquid) return nullptr;
        auto const& name=block.getTypeName();
        int variant=-1;
        if(name=="minecraft:seagrass" || name=="minecraft:double_plant") {
            for(auto const& [id,entry]:*block.getBlockType().mStates) {
                auto const& type=entry.mState->mName->getString();
                if(type=="sea_grass_type" || type=="seagrass_type" || type=="double_plant_type") {
                    variant=entry.get<int>(block.getData());
                    break;
                }
            }
        }
        hardware::State attachment{};
        // Decode the state's own descriptor, never infer axis or attachment
        // from the data word. An absent property leaves this block vanilla.
        switch(fixture(name)) {
        case Fixture::Chain:
            attachment.vertical=block.getState<::PillarAxis>(::VanillaStates::PillarAxis())==::PillarAxis::Y;
            break;
        case Fixture::Lantern:
            attachment.hanging=block.getState<bool>(::VanillaStates::HangingBit()).value_or(false);
            break;
        default:break;
        }
        auto const* rule=table.findBedrock(name,variant,attachment);
        if(!rule || rule->type!=db::Type::Vine) return nullptr;
        auto const& type=block.getBlockType();
        if(type.getBlockEntityType()!=BlockActorType::Undefined) return nullptr;
        if(type.mIsOpaqueFullBlock && !canopy(name) && (name.starts_with("minecraft:") || name.find(':')==name.npos ||
           rule->id!=name)) return nullptr;
        return rule;
    }
    static bool safeShape(Block const& b,BlockSource const& region,BlockPos const& pos) {
        // Pack geometry may carry the full-block flag with collision disabled.
        // Resolve it once per selected piece, outside the discovery loop.
        auto const& type=b.getBlockType();
        if(!type.mIsOpaqueFullBlock || canopy(b.getTypeName())) return true;
        auto const box=type.getCollisionShape(b,region,pos,{});
        return box.max.x<=box.min.x || box.max.y<=box.min.y || box.max.z<=box.min.z;
    }
    bool linked(db::Rule const& r,Block const& b) const {
        if(canopy(r.id))return false;
        auto const* other=lookup(b);
        return other && rules.canLink(r.id,other->id);
    }
    void scan(BlockSource& source,Cell eye) {
        db::BlockScanCache<Block,db::Rule> cache;
        auto classify=[&](Block const& block) {
            if(auto const* plant=lookup(block)) return plant;
            return fixtures.classify(rules,block);
        };
        int const low=source.getMinHeight(),high=source.getMaxHeight();
        unsigned const width=unsigned(std::ceil(rules.global().range)+8)*2+1;
        int fuel=1800;
        for(int n=0;n<64 && fuel>0;++n) {
            int x=eye.x,z=eye.z,center=eye.y;
            if(n<8 && !recheck.empty()) {
                auto const [columnX,columnZ]=*recheck.begin();
                recheck.erase(recheck.begin());
                x=columnX;z=columnZ;
                ++stats.rechecks;
            } else {
                // Keep near discovery responsive even with a 400-block setting.
                // Reuse the same probe budget for the outer ring.
                // Skip out-of-range chunk centres without spending a terrain
                // probe. Bound retries at the corners of large scan squares.
                for(int attempt=0;attempt<8;++attempt) {
                    auto const delta=discovery.next(n,width,eye.y,low,high);
                    x=eye.x+delta.x;z=eye.z+delta.z;center=eye.y+delta.y;
                    if(n<32 || vines::inRange(eye,x>>4,z>>4,rules.global())) break;
                }
            }
            if(!vines::inRange(eye,x>>4,z>>4,rules.global()) || !source.hasChunksAt({x,eye.y,z},0,false)) continue;
            auto get=[&](int y)->Block const& {--fuel;++stats.probes;return source.getBlock({x,y,z});};
            for(int y=std::max(low,center-Discovery::half);y<std::min(high,center+Discovery::half+1) && fuel>0;++y) {
                auto const& block=get(y);
                auto const* rule=cache.find(block,classify);
                if(!rule) continue;
                if(rule->type!=db::Type::Vine) {
                    if(center==eye.y) fixtures.discover(*this,source,{x,y,z},block,rule);
                    continue;
                }
                // Reserve the possible full linked walk and root read. A
                // partial walk would incorrectly split a taller plant.
                if(fuel<int(maxColumn)+2) return;
                int bottom=y,top=y;
                while(bottom>low && y-bottom<int(maxColumn) && linked(*rule,get(bottom-1))) --bottom;
                while(top<high-1 && top-bottom<int(maxColumn) && linked(*rule,get(top+1))) ++top;
                y=top;
                if(top-bottom>=int(maxColumn)) continue;
                if(candidates.size()>=4096 && !candidates.contains({x,bottom,z})) continue;
                auto& c=candidates[{x,bottom,z}];
                c.bottom={x,bottom,z};c.top=top;c.seen=age;
                auto const& root=bottom==y?block:get(bottom);
                c.trial=db::packBlock(root.getTypeName())?std::optional(state(root)):std::nullopt;
            }
        }
    }

    float roll() {
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        return float(seed>>8)/16777216.f;
    }
    void updateStems(BlockSource& source,Cell eye) {
        for(auto it=live.begin();it!=live.end();) {
            auto& s=it->second;
            auto const bottom=s.parts.front().cell,top=s.parts.back().cell;
            bool keep=vines::inRange(eye,bottom.x>>4,bottom.z>>4,rules.global()) &&
                      source.hasChunksAt(at(bottom),0,false);
            bool reject=false,missing=false;
            if(keep) {
                // Visit the anchored end first. A complete hanging cut can
                // erase several lower cells before the next simulation tick.
                for(size_t index=0;index<s.parts.size();++index) {
                    auto& p=s.parts[s.rule->bottomFixed?index:s.parts.size()-1-index];
                    auto const& b=source.getBlock(at(p.cell));
                    if(state(b)!=p.slot->state) {
                        // Bedrock may update the new tip's age/berries first.
                        // A changed survivor invalidates the model, but cannot
                        // hide a removed cell farther down this same chain.
                        keep=false;
                        if(!b.isAir() && !b.getMaterial().mLiquid) continue;
                        if(s.receipt.confirmed && s.complete() && loose.size()+pending.size()<32) {
                            Stem cut;
                            if(s.chain.detach(p.cell,cut.chain,{roll(),{roll(),roll(),roll()}},rules.global()) &&
                               !cut.chain.expired()) {
                                cut.parts=s.parts;
                                cut.faces=s.faces;
                                cut.first=age;
                                pending.push_back(std::move(cut));
                            }
                        }
                        break;
                    }
                    if(p.slot->rejected()) {reject=true;break;}
                }
                if(keep && (bottom.y>source.getMinHeight() && linked(*s.rule,source.getBlock({bottom.x,bottom.y-1,bottom.z}))))
                    keep=false;
                if(keep && top.y<source.getMaxHeight()-1 && linked(*s.rule,source.getBlock({top.x,top.y+1,top.z})))
                    keep=false;
                if(keep && !reject && !s.complete()) {
                    bool const expired=CaptureRetry::expired(age-s.first,[&] {
                        try {return s.bind();}
                        catch(std::exception const&) {++stats.errors;return false;}
                    });
                    if(!s.trial && s.parts.front().slot->kind==Fixture::None &&
                       (expired || candidates[it->first].capture.probe(age,age-s.first))) {
                        for(auto const& piece:s.parts) {
                            if(piece.slot->read() || piece.slot->rejected()) continue;
                            missing=true;
                            if(!expired) touch(piece.cell);
                        }
                    }
                    reject=expired;
                }
                if(reject && s.trial && !s.complete() && ledger.missed(*s.trial,age))
                    ll::mod::NativeMod::current()->getLogger().info(
                        "Dynamic block {} keeps its normal model. The terrain renderer did not supply a usable model",s.rule->id);
            }
            if(keep && !reject) {
                auto& c=candidates[it->first];
                c.bottom=bottom;c.top=top.y;c.seen=age;c.trial=s.trial;
                if(s.complete()) c.capture={};
                ++it;
            } else {
                if(reject) {
                    ++stats.declined;
                    if(measureMotion && stats.declined<=24)
                        ll::mod::NativeMod::current()->getLogger().info(
                            "Plant capture {} at {} {} {} missing {} age {} found {} of {}",
                            s.rule->id,bottom.x,bottom.y,bottom.z,missing,age-s.first,
                            std::count_if(s.parts.begin(),s.parts.end(),[](auto& p){return bool(p.slot->read());}),s.parts.size());
                    auto& candidate=candidates[it->first];
                    candidate.retry=age+candidate.capture.cooldown(missing);
                }
                else {
                    candidates.erase(it->first);
                    // Side connection requests a local state recheck after a
                    // split. Surviving segments may now form separate columns.
                    if(s.rule->sideConnection && recheck.size()<128 &&
                       vines::inRange(eye,bottom.x>>4,bottom.z>>4,rules.global()))
                        recheck.emplace(bottom.x,bottom.z);
                }
                retire(s);
                it=live.erase(it);
            }
        }
    }
    void select(BlockSource& source,Cell eye,Vec pos) {
        sorted.clear();
        nearest.clear();
        sorted.reserve(candidates.size());
        for(auto it=candidates.begin();it!=candidates.end();) {
            auto& c=it->second;
            if(age-c.seen>600 || !vines::inRange(eye,c.bottom.x>>4,c.bottom.z>>4,rules.global())) {
                it=candidates.erase(it);continue;
            }
            if(age>=c.retry) {
                c.distance=vines::distanceSquared(pos,c.box());
                sorted.push_back(&c);
            }
            ++it;
        }
        db::limitTrials(sorted,ledger,age,[](Candidate const& c){return c.trial;},
            [&](Candidate const& c){return live.contains(key(c.bottom));},
            [](Candidate const& c){return c.distance;});
        for(auto* c:sorted)c->needsModel=ledger.needsModel(c->trial);
        auto const count=fixtures.choose(*this,sorted,eye,pos,source);
        std::partial_sort(sorted.begin(),sorted.begin()+count,sorted.end(),[&](auto const* a,auto const* b){
            return db::preferBlock(a->needsModel,a->distance,key(a->bottom),b->needsModel,b->distance,key(b->bottom));
        });
        std::set<Key> keep;
        size_t parts=0;
        for(size_t n=0;n<count;++n) {
            auto& candidate=*sorted[n];
            auto const p=candidate.bottom;
            auto const k=key(p);
            auto const amount=size_t(candidate.top-p.y+1);
            if(!amount || amount>maxColumn || amount+parts>maxParts || !source.hasChunksAt(at(p),0,false)) continue;
            if(!live.contains(k)) {
                auto const* rule=lookup(source.getBlock(at(p)));
                if(!rule || (p.y>source.getMinHeight() && linked(*rule,source.getBlock({p.x,p.y-1,p.z}))) ||
                   (candidate.top<source.getMaxHeight()-1 && linked(*rule,source.getBlock({p.x,candidate.top+1,p.z})))) {
                    candidate.retry=age+20;continue;
                }
                Stem s;
                s.first=age;s.rule=rule;s.trial=candidate.trial;
                for(int y=p.y;y<=candidate.top;++y) {
                    auto const& b=source.getBlock({p.x,y,p.z});
                    if((y==p.y ? lookup(b)!=rule : !linked(*rule,b)) || !safeShape(b,source,{p.x,y,p.z})) break;
                    auto const kind=fixture(b.getTypeName());
                    uint8_t const light=kind==Fixture::Lantern?b.getBlockType().getLightEmission(b).mValue:0;
                    s.parts.push_back({{p.x,y,p.z},std::make_shared<Slot>(state(b),kind,light),{}});
                }
                if(s.parts.size()!=amount) {candidate.retry=age+20;continue;}
                for(auto& piece:s.parts) {
                    touch(piece.cell);
                    stats.chains+=piece.slot->kind==Fixture::Chain;
                    stats.lanterns+=piece.slot->kind==Fixture::Lantern;
                }
                live.emplace(k,std::move(s));++stats.selected;
            }
            keep.insert(k);
            nearest.push_back(&live.at(k));
            parts+=amount;
        }
        for(auto it=live.begin();it!=live.end();) {
            if(keep.contains(it->first)) {++it;continue;}
            retire(it->second);
            it=live.erase(it);
        }
        stats.peak=std::max(stats.peak,live.size());
    }
    void fillPending(Stem& s) {
        if(s.trial || s.complete() || age-s.first<12 || (age-s.first)%10!=2) return;
        auto const& id=s.rule->id;
        if(id!="minecraft:weeping_vines" && id!="minecraft:kelp" && id!="minecraft:twisting_vines")return;
        auto const pos=s.parts.front().cell;
        for(auto const* other:nearest) {
            if(other==&s || other->rule!=s.rule || !other->receipt.confirmed || other->trial)continue;
            auto const base=other->parts.front().cell;
            if(std::abs(pos.x-base.x)>4 || std::abs(pos.z-base.z)>4)continue;
            for(size_t i=0;i<s.parts.size();++i) {
                auto& piece=s.parts[i];
                if(piece.slot->read())continue;
                int const j=piece.cell.y-base.y;
                if(j<0 || size_t(j)>=other->parts.size() || (i==0)!=(j==0) ||
                   (i+1==s.parts.size())!=(size_t(j)+1==other->parts.size()))continue;
                auto const& donor=other->parts[j];
                if(piece.slot->seed(donor.slot->state,donor.slot->read()))++stats.shared;
            }
        }
    }
    void simulate(Scene& scene,particles::Resource const& resource) {
        auto old=latest.load();
        int const result=old?old->result.load():-1;
        auto next=std::make_shared<Frame>();
        next->tick=age;next->level=level;next->resource=resource;
        auto targets=std::make_shared<Requests>();
        targets->dimension=dimension;
        size_t faces=0;
        // The render face budget belongs to the closest plants first.
        // Map nodes are stable until the next tick's updateStems.
        for(auto* selected:nearest) {
            auto& s=*selected;
            fillPending(s);
            for(auto const& piece:s.parts) targets->cells.emplace(key(piece.cell),piece.slot);
            bool ready=false;
            try {ready=s.bind();} catch(std::exception const&) {++stats.errors;}
            if(ready) for(auto const& piece:s.parts) {
                auto const& b=scene.terrain.source.getBlock(at(piece.cell));
                if(state(b)==piece.slot->state && db::packBlock(b.getTypeName())) ledger.captured(piece.slot->state);
            }
            bool present=ready && resource && faces+s.faces<=particles::faceCap;
            if(present) {
                scene.own=s.chain.bounds();
                auto const wet=scene.wet,wind=scene.windy,actors=scene.collisions;
                auto const report=s.chain.advance(.05,scene);
                if(measureMotion && s.receipt.confirmed && report.steps) {
                    auto& m=confirmedTypes[s.rule->id];
                    m.wet+=scene.wet-wet;
                    m.wind+=scene.windy-wind;
                    m.overlap+=scene.collisions-actors;
                    auto const root=s.chain.block(0);
                    auto const pivot=*s.chain.hookPosition();
                    auto const pt=*s.chain.worldPoint(0,pivot-root->cell.position());
                    auto const end=s.chain.size()-1;
                    auto const tip=s.chain.block(end);
                    auto const displacement=s.chain.pose(end)->position-tip->cell.position()-tip->offset;
                    m.anchorSq=std::max(m.anchorSq,(pt-pivot).sq());
                    m.tipSq=std::max(m.tipSq,displacement.sq());
                }
                stats.steps+=report.steps;stats.contacts+=report.contacts;
                if(s.parts.front().slot->kind!=Fixture::None) stats.fixtureContacts+=report.contacts;
                present=report.steps==2 && !report.invalid && !report.unavailable && !report.overflow;
            }
            bool const confirmed=s.receipt.ready(age,present,old?old->tick:0,result);
            if(confirmed && !s.reported) {
                s.reported=true;
                ++confirmedTypes[s.rule->id].columns;
                if(measureMotion && stats.selected<=256) {
                    auto const p=s.parts.front().cell;
                    ll::mod::NativeMod::current()->getLogger().info("Plant submitted {} {} {} {} length {} delay {}",s.rule->id,p.x,p.y,p.z,s.parts.size(),age-s.first);
                }
            }
            for(auto const& piece:s.parts) {
                if(piece.slot->permit(confirmed?piece.model:Model{})) {
                    if(confirmed) touch(piece.cell);else fallback(piece.cell);
                }
            }
            if(!present) continue;
            s.publish(*next,scene.terrain.source);
            faces+=s.faces;
        }
        fixtures.advance(*this,scene,targets->cells,bool(resource),old?old->tick:0,result,next->samples,faces);
        scene.own={{},{}};
        for(auto it=loose.begin();it!=loose.end();) {
            auto& s=*it;
            bool const available=scene.terrain.source.hasChunksAt(at(s.parts.front().cell),0,false);
            if(!available || s.chain.advance(.05,scene).steps==0 || s.chain.expired()) {
                it=loose.erase(it);continue;
            }
            if(resource && faces+s.faces<=particles::faceCap) {
                s.publish(*next,scene.terrain.source);
                faces+=s.faces;
            }
            ++it;
        }
        stats.wind+=scene.windy;stats.wet+=scene.wet;stats.actorTests+=scene.collisions;
        requests.store(targets->cells.empty()?nullptr:targets);
        latest.store(next->samples.empty()?nullptr:next);
    }
    void run(LocalPlayer& player,Dimension& dim,WeatherConfig const& weather,WindDomain& field,
             std::span<Actor* const> actors) {
        auto const here=reinterpret_cast<uintptr_t>(&dim);
        auto const world=reinterpret_cast<uintptr_t>(&player.getLevel());
        if(here!=dimension || level!=world) {
            clear();dimension=here;level=world;
            auto tiles=std::make_shared<TerrainTiles>();
            tiles->dimension=dimension;
            terrainTiles.store(std::move(tiles));
        }
        auto const e=player.getEyePos();
        Vec const pos{e.x,e.y,e.z};
        if(!native::position(pos)) {clear();return;}
        Cell const eye{int(std::floor(e.x)),int(std::floor(e.y)),int(std::floor(e.z))};
        auto& source=dim.getBlockSourceFromMainChunkSource();
        ++age;++stats.ticks;
        servePacks();
        updateStems(source,eye);
        // Neighbor removals can arrive over several client ticks. Keep the
        // original poses briefly and never draw over a remaining world block.
        for(auto it=pending.begin();it!=pending.end();) {
            auto& cut=*it;
            bool const loaded=source.hasChunksAt(at(cut.chain.block(0)->cell),0,false);
            bool clear=loaded;
            for(size_t i=0;clear && i<cut.chain.size();++i) {
                auto const& b=source.getBlock(at(cut.chain.block(i)->cell));
                clear=b.isAir() || b.getMaterial().mLiquid;
            }
            if(clear) {
                if(cut.parts.front().slot->kind!=Fixture::None) ++stats.fixtureCuts;
                loose.push_back(std::move(cut));
                ++stats.cuts;
            } else if(loaded && age-cut.first<8) {++it;continue;}
            it=pending.erase(it);
        }
        scan(source,eye);
        select(source,eye,pos);
        if(live.empty() && loose.empty() && !fixtures.active()) {
            hardware::client::publishSigns({});
            requests.store({});latest.store({});
        } else {
            auto resource=particles::definition(player);
            if(!resource) {
                unsigned checked=0;
                for(auto* a:actors) {
                    if(++checked>24) break;
                    if(!a || !a->isAlive() || &a->getDimension()!=&dim) continue;
                    resource=particles::definition(*a);
                    if(resource) break;
                }
            }
            Scene scene(terrain,player,dim,weather,field,actors);
            simulate(scene,resource);
        }
        drain(dim,3);
    }
};
std::mutex lifecycle;
std::unique_ptr<World> session;
}

bool start(std::filesystem::path const& path) {
    std::lock_guard guard(lifecycle);
    if(installed) return false;
    auto& log=ll::mod::NativeMod::current()->getLogger();
    try {
        measureMotion=std::filesystem::exists(path.parent_path()/"sample-views.enabled");
        confirmedTypes.clear();
        auto draft=db::config::profile(path);
        if(!draft.global.enabled || draft.rows.empty()) return true;
        includeFoliage(draft);
        auto instance=std::make_unique<World>();
        instance->rules.apply(draft);
        auto breakTable=std::make_shared<db::Catalog const>(instance->rules);
        if(VegetationPass::hook()<0) {log.warn("Vegetation capture unavailable. Keeping vanilla plants.");return true;}
        installed=true;
        startPacks(std::any_of(draft.rows.begin(),draft.rows.end(),[](auto const& r){
            return db::packBlock(r.id) || db::packBlock(r.partner);
        }));
        log.info("Vegetation enabled with {} dynamic mappings, range {}, budget {}",draft.rows.size(),
                 draft.global.range,draft.global.maxLoadedDynamicBlocks);
        instance->fixtures.start(draft);
        session=std::move(instance);
        breakRules.store(std::move(breakTable));
        enabled=true;
        return true;
    } catch(std::exception const& e) {
        log.warn("Vegetation unavailable, keeping vanilla plants. {}",e.what());
        return true;
    }
}
bool active() {return enabled.load();}
bool terrainSkin(Block const& block,debris::draw::Skin& skin) {
    auto tiles=terrainTiles.load();
    if(!tiles)return false;
    std::lock_guard lock(tiles->guard);
    auto const found=tiles->byState.find(state(block));
    if(found==tiles->byState.end())return false;
    skin.tiles=found->second.tiles;
    return true;
}
// PhysicsUpdater skips ordinary fracture for a linked dynamic block even
// outside the simulation budget. Never access a live stem from an event.
bool ownsBreak(Block const& previous,BlockSource const& region,BlockPos const& pos,bool& hinged) {
    auto const table=breakRules.load();
    hinged=table && hardware::client::hingedBreak(*table,previous);
    if(hinged)return false;
    // A pack block without a captured model has nothing to detach. Leave its
    // break to the ordinary fracture effect.
    if(!table || !linkedBreak(World::lookupState(*table,previous)) || !World::safeShape(previous,region,pos) ||
       !ledger.ownsBreak(previous.getTypeName(),state(previous))) return false;
    ++excludedBreaks;
    return true;
}
void reset() {
    std::lock_guard guard(lifecycle);
    if(session) session->clear();
}
bool stop() {
    enabled=false;
    breakRules.store({});
    std::lock_guard guard(lifecycle);
    if(session) session->clear();
    if(!hardware::client::disableSigns()) return false;
    if(!stopPacks()) return false;
    if(installed && !VegetationPass::unhook()) return false;
    installed=false;
    if(inFlight.load()) return false;
    if(session) {
        ll::mod::NativeMod::current()->getLogger().info(
            "Vegetation ticks {} probes {} selected {} peak {} calls {} captures {} layout {} shape {} hidden {} "
            "batches {} faces {} failed {} dirty {} declined {} steps {} wind {} wet {} actorTests {} contacts {} cuts {} errors {} avgUs {} maxUs {}",
            stats.ticks,stats.probes,stats.selected,stats.peak,observed.load(),captures.load(),layouts.load(),unsupported.load(),
            hidden.load(),submitted.load(),drawn.load(),failed.load(),stats.rebuilds,stats.declined,stats.steps,stats.wind,
            stats.wet,stats.actorTests,stats.contacts,stats.cuts,stats.errors,stats.ticks?stats.micros/stats.ticks:0,stats.peakMicros);
        ll::mod::NativeMod::current()->getLogger().info(
            "Suspended blocks chains {} lanterns {} calls {} captures {} hidden {} chainDraws {} lanternDraws {} contacts {} cuts {} sideRechecks {}",
            stats.chains,stats.lanterns,fixtureCalls.load(),fixtureCaptured.load(),fixtureHidden.load(),
            chainDrawn.load(),lanternDrawn.load(),stats.fixtureContacts,stats.fixtureCuts,stats.rechecks);
        auto& log=ll::mod::NativeMod::current()->getLogger();
        log.info("Pack geometry steps {} sections {} selected {} captured {} missed {} hidden {}",
            packProbe.size(),packBuilds.load(),packGates.load(),packCaptures.load(),packMissed.load(),packHidden.load());
        log.info("Linked block breaks excluded from fracture {}",excludedBreaks.load());
        if(captureStates.first+captureStates.second)
            log.info("Pack block states with a moving model {} kept vanilla {}",captureStates.first,captureStates.second);
        if(measureMotion)log.info("Plant models shared {}",stats.shared);
        for(auto const& [id,m]:confirmedTypes) {
            if(measureMotion) log.info("Dynamic block submitted {} columns {} wind {} wet {} actor {} tip {:.5f} anchor {:.5f}",
                id,m.columns,m.wind,m.wet,m.overlap,std::sqrt(m.tipSq),std::sqrt(m.anchorSq));
        }
        session->fixtures.report();
        session.reset();
    }
    return true;
}
void tick(LocalPlayer& player,Dimension* dim,WeatherConfig const& weather,WindDomain& field,
          std::span<Actor* const> actors) {
    std::lock_guard guard(lifecycle);
    if(!session || !enabled) return;
    if(!dim || dim!=&player.getDimension() || !player.getLevel().isClientSide()) {session->clear();return;}
    auto const start=std::chrono::steady_clock::now();
    try {session->run(player,*dim,weather,field,actors);}
    catch(std::exception const&) {++stats.errors;session->clear();}
    auto const us=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
    stats.micros+=us;
    stats.peakMicros=std::max(stats.peakMicros,us);
}
uintptr_t levelKey() {
    auto const frame=latest.load();
    return frame?frame->level:0;
}
void render(uintptr_t level,BaseActorRenderContext& context) {
    InFlight guard;
    auto const frame=latest.load();
    if(!frame || frame->level!=level || !enabled || !context.mImpl) return;
    try {
        auto const& texture=context.mItemRenderer.mAtlasTexture.get();
        auto const resource=frame->resource.lock();
        bool ready=resource && texture.mClientTexture && texture.mResourceLocationPtr &&
                   texture.mClientTexture->mIsMissingTexture!=IsMissingTexture::Yes &&
                   texture.mResourceLocationPtr->mPath->value=="atlas.terrain";
        if(ready) {
            static thread_local particles::Build batch;
            batch.faces.clear();
            for(auto const& part:frame->samples) {
                if(!append(batch,part,context.mFrameAlpha)) {ready=false;break;}
            }
            if(ready && !batch.faces.empty()) {
                auto const result=particles::submit(context.mScreenContext,context.mImpl->mCameraTargetPosition.get(),
                    context.mImpl->mCameraPosition.get(),texture,resource,batch);
                if(result.result==particles::Result::Submitted && result.count==batch.faces.size()) {
                    frame->result.store(1);++submitted;drawn+=result.count;
                    chainDrawn+=frame->chainParts;lanternDrawn+=frame->lanternParts;
                    return;
                }
            }
        }
    } catch(std::exception const&) {}
    frame->result.store(-1);++failed;
}
} // namespace physics_pro::vegetation
