#include "BlockDebrisRender.h"
#include "RagdollCapture.h"
#include "client/ItemEffects.h"
#include "client/ThrowableEffects.h"
#include "client/Wearables.h"
#include "client/Vegetation.h"
#include "client/SmokeClient.h"
#include "client/FireClient.h"
#include "client/Banners.h"
#include "MobDraw.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core_graphics/TextureSetLayerType.h"
#include "BlockDebrisDraw.h"
#include "DebrisClock.h"
#include "BlockDebrisMining.h"
#include "BlockDebrisParticles.h"
#include "client/WeatherParticles.h"
#include "client/ReplayOceanDraw.h"
#include "mc/client/particlesystem/particle/ParticleRenderData.h"
#include "mc/client/particlesystem/particle/ParticleRenderer.h"
#include "ll/api/memory/Hook.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TessellatorQuadInfo.h"
#include "mc/client/renderer/actor/ItemRenderer.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "mc/world/level/block/definition/BlockDefinition.h"
#include "mc/world/level/block/definition/BlockDefinitionGroup.h"
#include "mc/world/level/block/definition/BlockPermutationDescription.h"
#include "mc/world/actor/RenderParams.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/world/level/block/components/BlockMaterialInstance.h"
#include "mc/world/level/block/components/BlockMaterialInstancesDescription.h"
#include "mc/client/renderer/block/TextureItem.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/client/renderer/texture/TextureUVCoordinateSet.h"
#include "mc/common/client/renderer/helpers/MeshHelpers.h"
#include "mc/deps/core/file/PathBuffer.h"
#include "mc/deps/core/renderer/RenderMaterialInfo.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/RenderMaterial.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/resources/OffscreenCaptureDescription.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/world/Flip.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/block/VanillaStates.h"
#include "mc/world/level/block/states/BlockStateVariant.h"
#include "mc/world/level/dimension/Dimension.h"
#include "ReplayView.h"
#include "TesseraDebris.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <sstream>
#include <variant>

namespace physics_pro::debris {
namespace {
enum Layer : size_t {Opaque,Cutout,Blend,LayerCount};
constexpr char const* materials[LayerCount]={"particles_opaque","particles_alpha","particles_blend"};
struct Key {
    std::string name;
    uint32_t data;
    bool white{};
    uint32_t color{};
    unsigned tint{};
    SourceState source{};
    bool resolved{};
    pack::PendingFaces pending{};
};
struct Frame {
    pack::Epoch packEpoch{};
    uint64_t serial{};
    std::chrono::steady_clock::time_point publishedAt{};
    bool nether{},taggedPack{};
    uintptr_t level{};
    std::weak_ptr<::ActorResourceDefinition> resources;
    std::vector<draw::Instance> instances;
    std::vector<draw::Skin> skins;
    std::vector<Key> keys;
    std::vector<float> cellLight;
};
struct Record {
    uint64_t batches{},count{};
    std::string name,material,atlas;
    uint32_t data{},color{};
    unsigned tint{},state{};
    bool missing{};
    size_t capture{};
    double minCell=1.,maxCell{},minLight=1.,maxLight{},minAlpha=1.,maxScale{},front{};
    Vec position{},rgb{};
    draw::UV uv{};
};
std::mutex diagnosticLock;
std::array<Record,LayerCount> records;
std::atomic_uint64_t customResolved{},customFallback{},permuted{},evaluations{},reused{};
constexpr size_t maxInstances=512,maxVertices=49152;
std::atomic<std::shared_ptr<Frame const>> latest,history;
// The block pass owns the authoritative atlas and interpolation fraction.
// Keep only a texture handle and scalar view metadata, never render contexts.
struct AtlasView {
    uintptr_t level;
    unsigned client;
    double partial;
    bool gameplay{};
    std::shared_ptr<Frame const> bodies,prior;
    mce::TexturePtr texture;
    AtlasView(uintptr_t id,BaseActorRenderContext& ctx)
        :level(id),client(ctx.mScreenContext.subClientId),partial(ctx.mFrameAlpha),
         texture(ctx.mItemRenderer.mAtlasTexture.get()) {}
};
std::atomic<std::shared_ptr<AtlasView const>> currentAtlas;
std::atomic_uint64_t sequence{};
struct MotionStats {
    uint64_t id{},frames{},stationary{},reverse{},spikes{},missed{};
    double previous{},maxError{};
    uint64_t clipped{},interior{},boundary{},bufferedFrames{};
    Vec point{};
    std::chrono::steady_clock::time_point time{};
    void record(Frame const& frame,double fraction) {
        auto const& item=frame.instances.front();
        auto const now=std::chrono::steady_clock::now();
        double const ms=std::chrono::duration<double,std::milli>(now-time).count();
        double const cursor=double(frame.serial)+fraction;
        auto const delta=item.p-item.old;
        auto const p=item.old+delta*fraction;
        if(id==item.id && ms>1 && ms<100 && delta.sq()>1.e-6) {
            ++frames;
            double const advanced=(cursor-previous)*50.;
            double const error=std::abs(advanced-ms);
            if(advanced<-.1) ++reverse;
            if((point-p).sq()<1.e-12) {
                ++stationary;
                if(fraction>=.999999) ++clipped;
                else if(fraction<=.000001) ++boundary;
                else ++interior;
            }
            if(error>12.) ++spikes;
            if(advanced>55.) ++missed;
            maxError=std::max(error,maxError);
        }
        time=now;previous=cursor;point=p;id=item.id;
    }
};
MotionStats motion,rawMotion;
struct StallCounts {
    uint64_t inGame{},menu{},stale{},run{},longest{},active{},activeHeld{},rawActiveHeld{};
    double oldest{};
} stalls;
std::atomic_uint64_t captured{},modern{},emptyPasses{},noView{},wrongView{};
std::atomic<RenderMode> mode{RenderMode::Off};
std::atomic_uint64_t calls{},passes{},published{},missing{},overflow{},skipped{},unavailable{},rejected{},submitted{},vertices{};
std::atomic_uint inFlight{};
bool installed=false;
struct Busy { Busy(){++inFlight;} ~Busy(){--inFlight;} };
bool particleInstalled=false;
std::array<uint64_t,7> spriteResults{};
uint64_t spriteFaces{},spriteBodies{},spriteSkipped{},spriteApprox{},spriteErrors{},spritePlayer{},spriteOther{};
uint64_t spriteTaggedPasses{},spriteTaggedFaces{};
std::atomic_uint64_t spriteInner{};

// Data-driven full cubes can bypass the custom mesh pipeline entirely.
// Read their live block definition, never the legacy default dirt slot.
BlockMaterialInstancesDescription const* materialTable(BlockComponentGroupDescription const& groupData) {
    auto const& map=*groupData.mCerealDescriptions->mMap;
    BlockComponentDescription const* desc=nullptr;
    for(auto const& [key,c]:map)
        if(key=="minecraft:material_instances" || key=="material_instances"){desc=c.get();break;}
    if(!desc)for(auto const& c:*groupData.mDescriptions) {
        if(!c)continue;
        auto const& id=c->getName();
        if(id=="minecraft:material_instances" || id=="material_instances"){desc=c.get();break;}
    }
    return static_cast<BlockMaterialInstancesDescription const*>(desc);
}
bool definitionSkin(Level& level,Block const& original,Key const& key,draw::Skin& skin) {
    auto const* group=level.getBlockDefinitions();
    if(!group)return false;
    auto const& defs=*group->mBlockDefinitions;
    auto it=defs.find(key.name);
    if(it==defs.end() || !it->second)return false;
    auto const& def=*it->second;
    auto table=materialTable(*def.mBaseComponents);
    // The source cell is already air. Evaluate the pack's compiled
    // conditions against its original registered state in pack order.
    for(auto const& entry:*def.mPermutationDescriptions) {
        auto const* candidate=materialTable(*entry.mComponents);
        if(!candidate)continue;
        auto const& test=*entry.mCondition;
        bool match=false;
        ++evaluations;
        if(auto value=std::get_if<float>(&*test.mImpl)) match=*value!=0.f;
        else if(std::get<0>(*test.mImpl)) {
            RenderParams params{};
            params.mBlock=&original;
            params.mLevel=&level;
            params.mBlockPos=BlockPos{key.source.x,key.source.y,key.source.z};
            params.mVariables=nullptr;
            auto const& result=test.evalGeneric(params);
            match=result.mType==MolangScriptArgType::Float && result.mPOD.mFloat!=0.f;
        }
        if(match){table=candidate;++permuted;}
    }
    if(!table)return false;
    auto const& instances=*table;
    auto const& materials=*instances.mMaterials;
    auto const& aliases=*instances.mMaterialMappings;
    static constexpr std::array<std::string_view,6> faces{"down","up","north","south","west","east"};
    draw::Tile fallback{};
    for(auto const& [id,material]:materials) {
        auto const& tex=material.mTextureName->mValue;
        if(tex.empty())continue;
        auto const tile=BlockGraphics::getTextureUVCoordinateSet(tex,0,0);
        draw::Tile t{{tile._u0,tile._v0},{tile._u1,tile._v1},0};
        if(!t.valid())continue;
        auto const& side=id.getString();
        if(side=="*" || (materials.size()==1 && aliases.empty()))fallback=t;
        for(unsigned i=0;i<6;++i)if(side==faces[i])skin.tiles[i]=t;
        // A face may name a different entry in the material table.
        for(auto const& [face,target]:aliases) if(target==side) {
            auto const& from=face.getString();
            if(from=="*")fallback=t;
            for(unsigned i=0;i<6;++i)if(from==faces[i])skin.tiles[i]=t;
        }
    }
    for(auto& t:skin.tiles)if(!t.valid())t=fallback;
    return std::all_of(skin.tiles.begin(),skin.tiles.end(),[](auto const& t){return t.valid();});
}
auto sourceBlock(Key const& key) {
    auto ref=key.source.captured ? Block::tryGetFromRegistry(key.source.runtime) :
        Block::tryGetFromRegistry(HashedString(key.name),ushort(key.data));
    if(key.source.captured && (!ref || ref->getTypeName()!=key.name || ref->getData()!=key.data))
        ref=Block::tryGetFromRegistry(HashedString(key.name),ushort(key.data));
    return ref;
}
draw::Skin resolveSkin(Key& key,Level& level,pack::Materials const& packs) {
    draw::Skin skin{};
    if(key.name.empty() || key.data>65535) return {};
    auto ref=sourceBlock(key);
    if(!ref || ref->isAir() || ref->getTypeName()!=key.name) return {};
    auto graphics=BlockGraphics::getForBlock(*ref);
    if(!graphics) return {};
    bool const custom=!key.name.starts_with("minecraft:");
    bool const captured=custom && (vegetation::terrainSkin(*ref,skin) || definitionSkin(level,*ref,key,skin));
    if(custom) {
        if(captured)++customResolved;
        else ++customFallback;
    }
    if(graphics->mTextureItems->empty() && !captured) return {};
    switch(graphics->mRenderLayer) {
    case BlockRenderLayer::RenderlayerOpaque:
    case BlockRenderLayer::RenderlayerSeasonsOpaque:break;
    case BlockRenderLayer::RenderlayerDoubleSided:
    case BlockRenderLayer::RenderlayerBlend:
    case BlockRenderLayer::RenderlayerBlendToOpaque:
    case BlockRenderLayer::RenderlayerLightSource:
    case BlockRenderLayer::RenderlayerSeasonsAlphatestToOpaque:
    case BlockRenderLayer::RenderlayerAlphatest:
    case BlockRenderLayer::RenderlayerAlphatestSingleSide:
    case BlockRenderLayer::RenderlayerAlphatestSingleSideToOpaque:
    case BlockRenderLayer::RenderlayerAlphatestToOpaque:skin.alpha=true;break;
    default:
        if(!custom)return {};
        skin.alpha=true;
        break;
    }
    auto const& type=ref->getBlockType();
    int const variant=std::max(0,int(type.getVariant(*ref)));
    BlockPos const source{key.source.x,key.source.y,key.source.z};
    bool const door=key.name.ends_with("_door") && !key.name.ends_with("_trap_door");
    auto upper=door?ref->getState<bool>(VanillaStates::UpperBlockBit()):std::optional<bool>{};
    AABB scratch;
    auto const& box=type.getVisualShape(*ref,scratch);
    if(!upper.has_value())skin.region={{box.min.x,box.min.y,box.min.z},{box.max.x,box.max.y,box.max.z}};
    if(!skin.region.valid())skin.region=Bounds{};
    auto const slots=graphics->mTextureItems->size();
    auto pick=[&](size_t slot,int index,unsigned flip){
        auto const& tile=key.source.captured ? graphics->getTexture(source,slot,index)
                                             : graphics->getTexture(slot,index);
        return draw::Tile{{tile._u0,tile._v0},{tile._u1,tile._v1},flip};
    };
    for(unsigned char i=0;i<6;++i) {
        unsigned const mapped=upper.has_value()?draw::textureFace(i,true,*upper):unsigned(type.getMappedFace(i,*ref));
        auto const slot=mapped<slots?mapped:0u;
        auto const flip=unsigned(type.getFaceFlip(i,*ref));
        if(skin.tiles[i].valid()){skin.tiles[i].flip=flip;continue;}
        if(!slots)return {};
        auto tile=pick(slot,variant,flip);
        // A model with a partial material table can still have a valid
        // face. Never substitute stone or a tile from another block.
        if(!tile.valid() && variant)tile=pick(slot,0,flip);
        if(!tile.valid() && slot)tile=pick(0,0,flip);
        skin.tiles[i]=tile;
    }
    auto const tint=uint32_t(graphics->getColor(int(key.data)));
    key.color=tint;
    key.tint=unsigned(type.mTintMethod);
    // Untinted faces (TintMethod::None) retain the source atlas RGB.
    skin.tint=draw::tintColor(key.tint!=0 && !key.white,tint);
    bool const overridden=packs.resolve(*ref,key.name,skin,key.pending);
    key.resolved=!custom || captured || overridden;
    return skin;
}

void submit(ScreenContext& screen,mce::TexturePtr const& atlas,std::vector<draw::Vertex> const& batch,Layer layer,RenderMode state,
            Frame const& frame,size_t first) {
    if(batch.empty()) return;
    // Vanilla particles_base uses Color and UV0 directly, with no dependence
    // on the most recently rendered actor's tile-light or overlay constants.
    auto const* name=materials[layer];
    mce::MaterialPtr material(mce::RenderMaterialGroup::common(),HashedString(name));
    auto service=screen.tessellator.mBufferResourceService.lock();
    auto const& info=material.mRenderMaterialInfoPtr.get();
    auto const& textureData=atlas.mClientTexture.get();
    if(!info || !info->mPtr || info->mHashedName->getString()!=name ||
       !textureData || !atlas.mResourceLocationPtr || !service) {++unavailable;return;}
    if(state==RenderMode::Observe) return;
    // This tessellator owns all temporary channels. Never interrupt a batch
    // in the shared scene tessellator, or touch the current matrix stack.
    Tessellator local(service);
    local.begin({},mce::PrimitiveMode::TriangleList,int(batch.size()),false);
    for(auto const& v:batch) {
        local.mNextUV[0]->emplace(float(v.uv.u),float(v.uv.v));
        local.color(float(v.color.x),float(v.color.y),float(v.color.z),float(v.alpha));
        local.vertex(float(v.position.x),float(v.position.y),float(v.position.z));
    }
    auto const& data=local.mMeshData.get();
    if(local.mCount!=batch.size() || data.mPositions->size()!=batch.size() ||
       data.mTextureUVs[0]->size()!=batch.size() || data.mColors->size()!=batch.size() ||
       !data.mNormals->empty() || !data.mTextureUVs[1]->empty() || !data.mTextureUVs[2]->empty()) {++rejected;return;}
    using Binding=std::variant<std::monostate,mce::TexturePtr,mce::ClientTexture,mce::ServerTexture>;
    Binding const texture(std::in_place_type<mce::TexturePtr>,atlas);
    MeshHelpers::renderMeshImmediately(screen,local,material,texture,OffscreenCaptureDescription{});
    ++submitted;
    vertices+=batch.size();
    auto const& item=frame.instances[first];
    auto const& key=frame.keys[item.skin];
    auto const& v=batch.front();
    auto const& forward=screen.camera.mForward.get();
    std::lock_guard guard(diagnosticLock);
    auto& r=records[layer];
    ++r.batches;r.count+=batch.size();
    r.name=key.name;r.data=key.data;r.tint=key.tint;r.color=key.color;
    r.material=info->mHashedName->getString();
    r.atlas=atlas.mResourceLocationPtr.get()->mPath->value;
    r.missing=textureData->mIsMissingTexture==IsMissingTexture::Yes;
    r.state=unsigned(textureData->mTextureLoadState);
    r.capture=0;
    r.minCell=std::min<double>(r.minCell,frame.cellLight[first]);
    r.maxCell=std::max<double>(r.maxCell,frame.cellLight[first]);
    r.minLight=std::min(r.minLight,item.brightness);
    r.maxLight=std::max(r.maxLight,item.brightness);
    r.minAlpha=std::min(r.minAlpha,v.alpha);r.maxScale=std::max(r.maxScale,item.scale);
    r.position=v.position;r.rgb=v.color;r.uv=v.uv;
    r.front=v.position.dot({forward.x,forward.y,forward.z});
}

struct MobView {ScreenContext& screen;Vec3 const& target;Vec3 const& camera;IClientInstance& client;};
bool drawMob(void* context,ragdoll::native::Batch const& batch) {
    auto const& view=*static_cast<MobView*>(context);
    auto submit=[&](mce::TexturePtr const& texture) {
        auto const& v=batch.vertices;
        if(batch.triangulated) {
            std::vector<particles::Build> chunks;
            if(batch.capeGrid && !batch.tagged) {
                if(!particles::mob::capeCells(chunks.emplace_back(),v))return false;
            } else if(!particles::mob::batches(chunks,v,batch.tagged)) return false;
            for(auto& chunk:chunks) {
                if(!batch.tagged && (batch.sky!=15 || batch.blockLight!=0))
                    for(auto& face:chunk.faces) {
                        face.sky=batch.sky;
                        face.blockLight=batch.blockLight;
                    }
                if(particles::submit(view.screen,view.target,view.camera,texture,batch.definition,chunk,batch.daylight).result!=
                    particles::Result::Submitted) return false;
            }
            return true;
        }
        particles::Build built;
        if(v.empty() || v.size()%6) return false;
        built.faces.reserve(v.size()/6);
        for(size_t i=0;i<v.size();i+=6) {
            // Native model cubes emit two ordered triangles per face: ABC, ACD.
            auto const& a=v[i];
            auto const& b=v[i+1];
            auto const& c=v[i+2];
            auto const& d=v[i+5];
            auto x=(b.position-a.position)*.5,y=(a.position-d.position)*.5;
            auto right=x.unit(),normal=x.cross(y).unit(),up=normal.cross(right);
            if((a.position+c.position-b.position-d.position).sq()>1.e-9) {
                if(!batch.solid || !particles::mob::append(built,std::span{v}.subspan(i,6),false))return false;
                continue;
            }
            particles::Sprite face{(a.position+c.position)*.5,right,up,normal,a.color,
                std::sqrt(x.sq()),y.dot(up),a.alpha,a.uv,c.uv};
            if(!particles::valid(face)) return false;
            built.faces.push_back(face);
        }
        return particles::submit(view.screen,view.target,view.camera,texture,batch.definition,built).result==
            particles::Result::Submitted;
    };
    if(!batch.solid) return batch.texture && submit(*batch.texture);
    auto group=view.client.getTextureGroup();
    if(!group) return false;
    auto white=group->getTexture(::ResourceLocation{::Core::PathView("textures/ui/white")},
                                 false,{},cg::TextureSetLayerType::Color);
    return white.mClientTexture && white.mClientTexture->mIsMissingTexture!=IsMissingTexture::Yes && submit(white);
}

void drawFrame(ScreenContext& screen,AtlasView const& view,Vec3 const& eye,Frame const& frame,RenderMode state) {
    auto& stack=screen.camera.worldMatrixStack.get();
    if(stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f)) {++skipped;return;}
    Vec const camera{eye.x,eye.y,eye.z};
    if(!camera.valid() || !(view.partial>=0 && view.partial<=1)) {++skipped;return;}
    ++passes;
    std::array<std::vector<draw::Vertex>,LayerCount> batch;
    std::array<size_t,LayerCount> first{};
    size_t used=0;
    for(size_t i=0;i<frame.instances.size();++i) {
        auto const& item=frame.instances[i];
        auto const& skin=frame.skins[item.skin];
        if(item.shape->faces.size()>(maxVertices-used)/3) {++overflow;continue;}
        Layer layer=(state==RenderMode::BlockPass && !skin.alpha)?Opaque:Cutout;
        if(item.opacity(view.partial)<1.) layer=Blend;
        auto& out=batch[layer];
        size_t const before=out.size();
        if(!before) first[layer]=i;
        if(!draw::append(out,item,skin,camera,view.partial,maxVertices)) ++rejected;
        used+=out.size()-before;
    }
    for(size_t i=0;i<LayerCount;++i)
        if(i!=Blend) submit(screen,view.texture,batch[i],Layer(i),state,frame,first[i]);
    submit(screen,view.texture,batch[Blend],Blend,state,frame,first[Blend]);
}

replay::RenderedView drawnView;
std::atomic<uintptr_t> exportLevel{};
LL_TYPE_INSTANCE_HOOK(
    DebrisPass,ll::memory::HookPriority::Normal,LevelRendererPlayer,
    &LevelRendererPlayer::$renderBlockEntities,void,BaseActorRenderContext& ctx,bool alpha
) {
    Busy guard;
    origin(ctx,alpha);
    if(alpha) return;
    ++calls;
    auto state=mode.load();
    if(state==RenderMode::Off) return;
    auto frame=latest.load();
    auto const level=reinterpret_cast<uintptr_t>(&mLevel);
    if(exportLevel.load(std::memory_order_relaxed)==level && ctx.mImpl && ctx.mIsOnScreen &&
       !ctx.mIsRenderingOnMap && ctx.mImpl->mOffscreenCaptureDescription->index()==0) {
        auto const& p=ctx.mImpl->mCameraPosition.get();
        drawnView.record(level,{p.x,p.y,p.z});
    }
    bool const hasBodies=frame && !frame->instances.empty() && frame->level==level;
    bool const plants=vegetation::levelKey()==level;
    bool const smokeView=smoke::levelKey()==level || flames::levelKey()==level;
    bool const atmosphere=weather_particles::levelKey()==level || replay::water::active.load()==level;
    if(!hasBodies && (state!=RenderMode::Atlas || (!plants && !smokeView && !atmosphere && wearables::levelKey()!=level && throwable::levelKey()!=level && item_effects::levelKey()!=level && ragdoll::native::levelKey()!=level))) return;
    if(!ctx.mImpl || !ctx.mIsOnScreen || ctx.mIsRenderingOnMap) {++skipped;return;}
    if(ctx.mImpl->mOffscreenCaptureDescription->index()!=0) {++skipped;return;}
    try {
        if(state==RenderMode::Atlas && (plants || smokeView || wearables::levelKey()==level || throwable::levelKey()==level || item_effects::levelKey()==level || ragdoll::native::levelKey()==level)) {
            // Death meshes must be submitted on every world frame, including
            // frames in which Bedrock has no visible particle bucket.
            auto& screen=ctx.mScreenContext;
            auto& stack=screen.camera.worldMatrixStack.get();
            if(!screen.tessellator.mTessellating && !stack.stack->empty() && *stack.top()._m==glm::mat4(1.f)) {
                auto const& camera=ctx.mImpl->mCameraPosition.get();
                MobView mobView{screen,ctx.mImpl->mCameraTargetPosition.get(),camera,ctx.mClientInstance};
                if(plants) vegetation::render(level,ctx);
                if(smokeView) {smoke::render(level,ctx);flames::render(level,ctx);}
                wearables::render(mLevel,ctx,{camera.x,camera.y,camera.z},ctx.mFrameAlpha,&mobView,drawMob);
                throwable::render(level,ctx.mFrameAlpha,&mobView,drawMob);
                item_effects::render(level,ctx.mFrameAlpha,&mobView,drawMob);
                ragdoll::native::render(level,{camera.x,camera.y,camera.z},ctx.mFrameAlpha,&mobView,drawMob);
            }
            if(!hasBodies && !atmosphere) return;
        }
        if(state==RenderMode::BlockPass) {
            AtlasView view(frame->level,ctx);
            drawFrame(ctx.mScreenContext,view,ctx.mImpl->mCameraPosition,*frame,state);
        } else {
            auto capture=std::make_shared<AtlasView>(level,ctx);
            // Keep the tick pair and its interpolation fraction together.
            capture->prior=history.load();
            if(hasBodies) capture->gameplay=static_cast<IClientInstance&>(ctx.mClientInstance).isInGameInputEnabled();
            capture->bodies=std::move(frame);
            currentAtlas.store(std::move(capture));
            ++captured;
        }
    } catch(std::exception const&) {++rejected;}
}

LL_TYPE_INSTANCE_HOOK(
    DebrisParticles,ll::memory::HookPriority::Normal,::ParticleRenderer,
    &::ParticleRenderer::renderParticles,void,::ScreenContext& screen,::Vec3 const& target,
    ::Vec3 const& cameraPos,::ParticleRenderData const& data
) {
    Busy guard;
    if(particles::drawing) {++spriteInner;origin(screen,target,cameraPos,data);return;}
    origin(screen,target,cameraPos,data);
    auto const state=mode.load();
    if(state!=RenderMode::Atlas && state!=RenderMode::Observe) return;
    auto const weatherLevel=weather_particles::levelKey();
    if(!weatherLevel && !currentAtlas.load()) return;
    if(screen.isDrawingUI || screen.isDrawingFirstPersonObjects || screen.isCapturingPanorama ||
       screen.tessellator.mTessellating) {++skipped;return;}
    auto view=currentAtlas.exchange({});
    if(!view) {++noView;return;}
    auto const& frame=view->bodies;
    if(view->client!=unsigned(screen.subClientId)) {++wrongView;return;}
    replay::ReplayDrawClock drawState;
    if(state==RenderMode::Atlas && replay::water::active.load()==view->level) {
        try {replay::water::draw(screen,target,cameraPos,view->texture,view->level,float(view->partial),drawState);}
        catch(std::exception const&) {++rejected;}
    }
    if(state==RenderMode::Atlas && weatherLevel && weatherLevel==view->level) {
        try {weather_particles::render(screen,target,cameraPos,view->partial,view->level,drawState);}
        catch(std::exception const&) {++rejected;}
    }
    if(!frame || frame->instances.empty()) return;
    if(view->level!=frame->level) {++wrongView;return;}
    ++modern;
    if(data.mParticles->empty()) ++emptyPasses;
    if(state==RenderMode::Atlas) {
        try {
            ++passes;
            static thread_local DebrisClock clock;
            static thread_local std::chrono::steady_clock::time_point last{};
            auto const now=std::chrono::steady_clock::now();
            double const elapsed=std::chrono::duration<double,std::milli>(now-last).count();
            last=now;
            auto const& prior=view->prior;
            // A reload can repack the terrain atlas while debris is in flight.
            // Never interpolate from old UVs into a different texture layout.
            auto const resources=frame->resources.lock();
            bool const buffered=prior && prior->serial+1==frame->serial && prior->level==frame->level &&
                prior->packEpoch==frame->packEpoch && !prior->instances.empty() && prior->nether==frame->nether &&
                resources && prior->resources.lock()==resources;
            double const cursor=clock.sample(frame->serial,view->partial,elapsed,buffered);
            auto const& chosen=cursor<0.?prior:frame;
            double const phase=cursor<0.?1.+cursor:cursor;
            auto result=particles::render(screen,target,cameraPos,view->texture,resources,
                                          chosen->instances,chosen->skins,phase,false,chosen->nether,chosen->taggedPack);
            if(result.result==particles::Result::Submitted) {++submitted;vertices+=result.count*4;}
            else ++unavailable;
            std::lock_guard lock(diagnosticLock);
            if(result.result==particles::Result::Submitted) {
                auto const held=motion.stationary,rawHeld=rawMotion.stationary,seen=motion.frames;
                rawMotion.record(*frame,view->partial);
                if(buffered) ++motion.bufferedFrames;
                motion.record(*chosen,phase);
                bool const repeat=motion.stationary!=held;
                if(view->gameplay) {
                    stalls.active+=motion.frames!=seen;
                    stalls.activeHeld+=repeat;
                    stalls.rawActiveHeld+=rawMotion.stationary!=rawHeld;
                }
                if(repeat) {
                    double const age=std::chrono::duration<double,std::milli>(now-frame->publishedAt).count();
                    if(view->gameplay) ++stalls.inGame;else ++stalls.menu;
                    if(age>100.) ++stalls.stale;
                    stalls.oldest=std::max(age,stalls.oldest);
                    stalls.longest=std::max(stalls.longest,++stalls.run);
                } else stalls.run=0;
            }
            ++spriteResults[size_t(result.result)];
            spriteFaces+=result.count;spriteBodies+=result.bodies;
            spriteSkipped+=result.skipped;spriteApprox+=result.approximated;
            if(frame->taggedPack) ++spriteTaggedPasses;
            spriteTaggedFaces+=result.tagged;

        } catch(std::exception const&) {
            ++rejected;
            std::lock_guard lock(diagnosticLock);
            ++spriteErrors;
        }
        return;
    }
    try {drawFrame(screen,*view,cameraPos,*frame,state);} catch(std::exception const&) {++rejected;}
}
}
bool drawFlag(BaseActorRenderContext& ctx,ragdoll::native::Batch const& batch) {
    if(!ctx.mImpl || !ctx.mIsOnScreen || ctx.mIsRenderingOnMap || ctx.mImpl->mOffscreenCaptureDescription->index()!=0 ||
       ctx.mScreenContext.tessellator.mTessellating)return false;
    MobView view{ctx.mScreenContext,ctx.mImpl->mCameraTargetPosition.get(),ctx.mImpl->mCameraPosition.get(),ctx.mClientInstance};
    return drawMob(&view,batch);
}
bool enableRender(RenderMode requested) {
    if(requested!=RenderMode::Atlas && requested!=RenderMode::Observe && requested!=RenderMode::BlockPass) return false;
    if(!installed) installed=DebrisPass::hook()>=0;
    if(installed && requested!=RenderMode::BlockPass && !particleInstalled) {
        particleInstalled=DebrisParticles::hook()>=0;
        if(!particleInstalled) {
            if(DebrisPass::unhook()) installed=false;
            return false;
        }
    }
    if(installed) mode=requested;
    return installed;
}
void clearRender() {
    latest.store({});history.store({});
    if(mode.load()==RenderMode::Off || (!weather_particles::levelKey() && !replay::water::active.load())) currentAtlas.store({});
}
bool disableRender() {
    mode=RenderMode::Off;
    clearRender();
    if(particleInstalled && !DebrisParticles::unhook()) return false;
    particleInstalled=false;
    if(installed && !DebrisPass::unhook()) return false;
    installed=false;
    return inFlight.load()==0;
}
RenderStats renderStats() {
    return {calls,passes,published,missing,overflow,skipped,unavailable,rejected,submitted,vertices,inFlight};
}
std::string renderDiagnostics() {
    std::ostringstream out;
    out.precision(4);
    std::lock_guard lock(diagnosticLock);
    out<<" [motion samples="<<motion.frames<<" held="<<motion.stationary<<" reverse="<<motion.reverse
       <<" >12ms="<<motion.spikes<<" skipped="<<motion.missed<<" maxErrorMs="<<motion.maxError<<']';
    out<<" [buffered="<<motion.bufferedFrames<<" end="<<motion.clipped<<" start="<<motion.boundary<<" interior="<<motion.interior<<"] [raw samples="<<rawMotion.frames<<" held="<<rawMotion.stationary<<" reverse="<<rawMotion.reverse
       <<" >12ms="<<rawMotion.spikes<<" maxErrorMs="<<rawMotion.maxError<<']';
    out<<" [gameplay samples="<<stalls.active<<" held="<<stalls.activeHeld<<" rawHeld="<<stalls.rawActiveHeld
       <<" guiHeld="<<stalls.menu<<" stale="<<stalls.stale<<" streak="<<stalls.longest<<" oldestMs="<<stalls.oldest<<']';
    stalls={};rawMotion={};motion={};
    out<<" [tessera queried="<<pack::queries.load()<<" faces="<<pack::replacements.load()
       <<" unmapped="<<pack::unmapped.load()<<" retries="<<pack::retries.load()
       <<" recovered="<<pack::recovered.load()<<"] [packMaterial resolved="<<customResolved.load()
       <<" fallback="<<customFallback.load()<<" conditions="<<evaluations.load()
       <<" matched="<<permuted.load()<<" reused="<<reused.load()<<"] [spriteStatus";
    for(auto n:spriteResults) out<<' '<<n;
    out<<" inner="<<spriteInner.load()<<" player="<<spritePlayer<<" other="<<spriteOther
       <<" bodies="<<spriteBodies<<" faces="<<spriteFaces<<" skipped="<<spriteSkipped
       <<" approx="<<spriteApprox<<" errors="<<spriteErrors
       <<" triPasses="<<spriteTaggedPasses<<" triFaces="<<spriteTaggedFaces<<']';
    out<<" [atlasCaptures="<<captured.load()<<" modern="<<modern.load()<<" empty="<<emptyPasses.load()
       <<" noAtlas="<<noView.load()<<" differentView="<<wrongView.load()<<']';
    for(size_t i=0;i<records.size();++i) {
        auto const& r=records[i];
        if(!r.batches) continue;
        out<<" ["<<i<<' '<<r.name<<'/'<<r.data<<" mat="<<r.material<<" atlas="<<r.atlas
           <<" load="<<r.state<<" missing="<<r.missing<<" capture="<<r.capture<<" batches="<<r.batches
           <<" verts="<<r.count<<" tint="<<r.tint<<'/'<<std::hex<<r.color<<std::dec
           <<" cell="<<r.minCell<<".."<<r.maxCell<<" light="<<r.minLight<<".."<<r.maxLight
           <<" rgb="<<r.rgb.x<<','<<r.rgb.y<<','<<r.rgb.z<<" minAlpha="<<r.minAlpha<<" maxScale="<<r.maxScale
           <<" uv="<<r.uv.u<<','<<r.uv.v<<" pos="<<r.position.x<<','<<r.position.y<<','<<r.position.z
           <<" forward="<<r.front<<']';
    }
    return out.str();
}
void keepDefinition(LocalPlayer& player) {
    if(auto own=particles::definition(player)) particles::lastDefinition=own;
    else if(particles::lastDefinition.expired())
        particles::lastDefinition=particles::otherDefinition(player,player.getLevel().getRuntimeActorList());
}
void forgetDefinition() {particles::lastDefinition.reset();}
void resetExportView() {
    exportLevel.store(0);
    drawnView.reset();
}
std::optional<Vec> renderedView(uintptr_t level) {
    exportLevel.store(level,std::memory_order_relaxed);
    auto const p=drawnView.tick(level);
    if(!p) return {};
    return Vec{p->x,p->y,p->z};
}
void publishRender(LocalPlayer& player,std::span<Body const> bodies,RuleBook const* rules,bool taggedPack,
                   std::optional<Vec> replayEye) {
    if(mode.load()==RenderMode::Off || bodies.empty()) {clearRender();return;}
    auto& blocks=player.getDimension().getBlockSourceFromMainChunkSource();
    auto old=latest.load();
    auto frame=std::make_shared<Frame>();
    frame->level=reinterpret_cast<uintptr_t>(&player.getLevel());
    auto const dimension=int(player.getDimensionId());
    frame->nether=dimension==1;
    frame->taggedPack=taggedPack && dimension==0;
    auto definition=particles::definition(player);
    bool const fromPlayer=bool(definition);
    if(!definition && old && old->level==frame->level) definition=old->resources.lock();
    if(!definition) definition=particles::lastDefinition.lock();
    if(!definition) definition=particles::otherDefinition(player,player.getLevel().getRuntimeActorList());
    if(definition) {
        particles::lastDefinition=definition;
        std::lock_guard lock(diagnosticLock);
        if(fromPlayer) ++spritePlayer;else ++spriteOther;
        frame->resources=definition;
    }
    auto& keys=frame->keys;
    pack::Materials packs;
    frame->packEpoch=packs.epoch;
    bool const sameResources=old && old->packEpoch==frame->packEpoch && old->level==frame->level &&
                             definition && old->resources.lock()==definition;
    // Index exact source cells once per publish. A blast can span hundreds
    // of cells with different atlas variants even in a single-material wall.
    std::array<uint16_t,maxInstances*2> indices{};
    static_assert((indices.size()&(indices.size()-1))==0 && maxInstances<65535);
    std::vector<Animation> animations;
    auto const eye=player.getEyePos();
    Vec const view=replayEye.value_or(Vec{eye.x,eye.y,eye.z});
    size_t previous=0;
    frame->instances.reserve(std::min(bodies.size(),maxInstances));
    frame->cellLight.reserve(std::min(bodies.size(),maxInstances));
    for(auto const& b:bodies) {
        if(frame->instances.size()>=maxInstances) {++overflow;continue;}
        if(!b.shape || !b.position.valid() || (b.position-view).sq()>96.*96. ||
           std::abs(b.position.x)>30000000 || std::abs(b.position.z)>30000000 ||
           b.position.y<blocks.getMinHeight() || b.position.y>=blocks.getMaxHeight()) continue;
        bool const white=b.transientParticle && !b.sprintParticle && mining::untinted(b.name);
        auto const& o=b.origin;
        draw::Instance const* last=nullptr;
        if(old && old->level==frame->level) {
            while(previous<old->instances.size() && old->instances[previous].id<b.id) ++previous;
            if(previous<old->instances.size()) last=&old->instances[previous];
        }
        size_t slot=(uint32_t(o.x)*73856093u ^ uint32_t(o.y)*19349663u ^ uint32_t(o.z)*83492791u ^
                     o.runtime ^ b.data ^ uint32_t(white) ^ (o.captured?0u:std::hash<std::string>{}(b.name)))&(indices.size()-1);
        while(indices[slot]){
            auto const& key=keys[indices[slot]-1];
            if(key.source==o && key.data==b.data && key.white==white && key.name==b.name)break;
            slot=(slot+1)&(indices.size()-1);
        }
        size_t index=indices[slot]?size_t(indices[slot]-1):keys.size();
        if(index==keys.size()) {
            if(index>=maxInstances){++overflow;continue;}
            indices[slot]=uint16_t(index+1);
            keys.push_back({b.name,b.data,white,0,0,b.origin});
            // A fragment keeps its source across ticks. Reuse successful
            // lookups only while the same body and resource set survive.
            auto const* prior=sameResources && last && last->id==b.id ? &old->keys[last->skin] : nullptr;
            if(prior && prior->resolved && prior->source==o && prior->data==b.data &&
               prior->white==white && prior->name==b.name) {
                keys.back()=*prior;
                frame->skins.push_back(old->skins[last->skin]);
                auto& key=keys.back();
                if(key.pending.due()){
                    auto ref=sourceBlock(key);
                    if(ref && !ref->isAir() && ref->getTypeName()==key.name)
                        packs.resolve(*ref,key.name,frame->skins.back(),key.pending);
                }
                ++reused;
            } else frame->skins.push_back(resolveSkin(keys.back(),player.getLevel(),packs));
            if(rules) animations.push_back(rules->animation(b.name));
        }
        if(!frame->skins[index].valid()) {++missing;continue;}
        auto const& p=b.position;
        BlockPos const pos{int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};
        if(!blocks.hasChunksAt(pos,0,false)) continue;
        float const cell=taggedPack?1.f:blocks.getBrightness(pos);
        if(!std::isfinite(cell)) continue;
        // A newly broken opaque cell can still carry its interior light for
        // a tick. Sample the exposed side in the same loaded column.
        float light=cell;
        if(!taggedPack && pos.y+1<blocks.getMaxHeight())
            light=std::max(light,blocks.getBrightness({pos.x,pos.y+1,pos.z}));
        bool const animated=rules && !b.transientParticle;
        Visual const visual=b.fire.burning()?Visual{b.fire.scale(),1.f}:
            animated?sample(animations[index],float(b.life)):Visual{};
        frame->instances.push_back(draw::snapshot(b,index,draw::fragmentLight(light),last,animated?&visual:nullptr));
        // Arke applies the light map after decoding debris, including
        // Overworld triangles. Keep the albedo independent of night light.
        if(taggedPack) {
            auto& item=frame->instances.back();
            item.brightness=1.;
            auto const pair=blocks.getBrightnessPair(pos);
            item.sky=pair.sky->mValue;
            item.blockLight=pair.block->mValue;
            if(pos.y+1<blocks.getMaxHeight()) {
                auto const up=blocks.getBrightnessPair({pos.x,pos.y+1,pos.z});
                item.sky=std::max<uint8_t>(item.sky,up.sky->mValue);
                item.blockLight=std::max<uint8_t>(item.blockLight,up.block->mValue);
            }
        }
        if(b.fire.burning()) frame->instances.back().brightness*=b.fire.light();
        frame->cellLight.push_back(cell);
    }
    if(frame->taggedPack) particles::triangles::allocateDetail(frame->instances);
    frame->publishedAt=std::chrono::steady_clock::now();
    frame->serial=++sequence;
    history.store(std::move(old));
    published+=frame->instances.size();
    latest.store(std::move(frame));
}
}
