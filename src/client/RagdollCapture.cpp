#include "client/ClientPhysics.h"
#include "RagdollCapture.h"
#include "FireParts.h"
#include "RemovalPolicy.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/network/LegacyClientNetworkHandler.h"
#include "mc/network/packet/RemoveActorPacket.h"
#include "mc/world/actor/ActorType.h"
#include "mc/world/level/Level.h"
#include <unordered_map>
#include "RagdollRoles.h"
#include "UndeadLayers.h"
#include <windows.h>
#include "RagdollPolicy.h"
#include "RagdollFire.h"
#include "client/PhysicsBurnClient.h"
#include "client/FireClient.h"
#include "MobRules.h"
#include "BlockDebrisConfig.h"
#include "MobFragments.h"
#include "JointBlood.h"
#include "BlockDebrisSprites.h"
#include <fstream>
#include "BlockDebrisClient.h"
#include "mc/deps/minecraft_renderer/game/ShadowContext.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include <random>
#include "mc/client/renderer/actor/ActorTextureInfo.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/ActorCategory.h"
#include "mc/world/actor/RenderParams.h"
#include "mc/client/world/actor/animation/ClientAnimationComponent.h"
#include "mc/world/actor/animation/BoneOrientation.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/actor/v2/RequestedDataDrivenRender.h"
#include "mc/client/renderer/actor/v2/GameplayRelatedRenderData.h"
#include "mc/client/renderer/actor/v2/DataDrivenRendererV2.h"
#include "mc/client/renderer/actor/ActorResourceDefinition.h"
#include "mc/client/renderer/controller/RenderController.h"
#include "mc/client/model/models/DataDrivenGeometry.h"
#include "mc/client/model/models/DataDrivenModel.h"
#include "mc/client/model/geom/ModelPart.h"
#include "mc/client/model/geom/Cube.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace physics_pro::ragdoll::native {
namespace {
struct Face {
    std::array<Vec,4> points;
    float u,v,w,h;
};
struct Segment {
    std::string name;
    Vec pivot;
    std::vector<Face> faces;
    unsigned surface;
    std::vector<Vec> sizes;
};
struct Pose {
    uint64_t actor{};
    Vec position;
    std::shared_ptr<::ActorResourceDefinition> definition;
    Vec velocity;
    rules::Choice choice;
    UaPresentationV1 presentation{};
    std::vector<std::shared_ptr<mce::TexturePtr const>> textures;
    std::vector<Segment> parts;
};
// Resolve only on eligible deaths. No cached pointers survive a DLL reload.
UaPresentationV1 presentationFor(std::string_view name) {
    UaPresentationV1 info{};
    if(name!="minecraft:zombie" && name!="minecraft:husk" && name!="minecraft:drowned" &&
       name!="minecraft:zombie_villager" && name!="minecraft:zombie_villager_v2")return {};
    HMODULE module{};
    if(!GetModuleHandleExW(0,L"fABsUndeadApocalypse.dll",&module))return {};
    auto get=reinterpret_cast<UaGetApiFn>(GetProcAddress(module,"fABsUndeadApocalypse_GetApi"));
    auto api=get?get(UA_PRESENTATION_VERSION):nullptr;
    bool found=api && api->version==UA_PRESENTATION_VERSION && api->size>=sizeof(UaApiV1) &&
               api->query && api->query(name.data(),uint32_t(name.size()),&info,sizeof(info));
    FreeLibrary(module);
    return found?info:UaPresentationV1{};
}
struct Request {uint64_t id;Actor* actor;};
struct Snapshot {uint64_t tick; Pose pose;};
std::unordered_map<uint64_t,Snapshot> snapshots;
removal::PlayerDeaths playerDeaths;
bool pvpEnabled{},removeHook{},traceRemovals{};
std::atomic_uint64_t removedEffects{},missedRemoval{};
std::atomic_bool enabled{};
rules::Book ruleset;
fragments::Patterns patterns;
int configuredMode{};
bool trianglePack{},worldTriangles{};
std::atomic_uint64_t faded{},originalCubes{},loosePieces{},fracturedFrames{},drawFailures{};
bool hooked{},replacement{};
std::atomic_uint busy{};
std::atomic_uint64_t submissions{},dying{},captured{},invalid{};
std::mutex guard;
std::array<uint64_t,64> recent{};
size_t cursor{};
float number(ExpressionNode const& e,RenderParams& params) {
    if(auto v=std::get_if<float>(&*e.mImpl)) return *v;
    if(!std::get<0>(*e.mImpl)) return 1.f;
    auto const& result=e.evalGeneric(params);
    return result.mType==MolangScriptArgType::Float ? result.mPOD.mFloat : 1.f;
}
std::shared_ptr<mce::TexturePtr const> texture(RenderController const& rc,ActorResourceDefinition const& def,RenderParams& params) {
    auto const& map=*def.mTextureMap;
    if(map.empty()) return {};
    auto it=map.size()==1 ? map.begin() : map.find("default");
    if(map.size()>1 && !rc.mTextures->empty()) {
        auto const& expr=rc.mTextures->front();
        if(expr.mImpl->index()==0 && std::get<0>(*expr.mImpl)) {
            auto const& value=expr.evalGeneric(params);
            if(value.mType==MolangScriptArgType::Variant) {
                if(auto set=std::get_if<MolangClientTextureSet>(&value.mData)) {
                    auto name=set->mName->getString();
                    if(name.starts_with("texture.")) name.erase(0,8);
                    if(auto entry=map.find(name);entry!=map.end()) it=entry;
                }
            }
        }
    }
    if(it==map.end()) return {};
    auto const& handle=it->second.mTexturePtrs->mColorTexture.get();
    auto const& data=handle.mClientTexture.get();
    if(!handle.mResourceLocationPtr || !data || data->mIsMissingTexture==IsMissingTexture::Yes) return {};
    return std::make_shared<mce::TexturePtr>(handle);
}
Vec rotated(Vec p,Vec center,Vec angles) {
    auto v=p-center;
    auto turn=[](double& x,double& y,double a){
        if(a==0) return;
        double const c=std::cos(a),s=std::sin(a),u=x;
        x=c*u-s*y;y=s*u+c*y;
    };
    turn(v.y,v.z,angles.x);turn(v.z,v.x,angles.y);turn(v.x,v.y,angles.z);
    return v+center;
}
bool collect(Actor& actor,Pose& pose,float alpha,std::vector<FireBox>* fire=nullptr) {
    auto* anim=actor.mAnimationComponent.get();
    if(!anim) return false;
    auto& params=*anim->mRenderParams;
    auto model=params.mModel.lock();
    if(!model || params.mActor!=&actor) return false;
    auto def=model->mResourceDefinition.lock();
    if(!def) return false;
    pose.definition=def;
    auto const& rigs=*anim->mBoneOrientations;
    auto pos=actor.getInterpolatedPosition(alpha);
    pose.position={pos.x,pos.y,pos.z};
    if(!fire) {
        auto delta=actor.getPosDelta();
        auto feet=actor.getFeetPos();
        Vec const origin{feet.x,feet.y,feet.z};
        std::optional<Vec> nearest;
        double best=64.;
        actor.getLevel().forEachPlayer([&](Player& player) {
            if(!player.isSpectator() && &player.getDimension()==&actor.getDimension()) {
                auto p=player.getFeetPos();
                Vec point{p.x,p.y,p.z};
                double const distance=(point-origin).sq();
                if(distance<best) {best=distance;nearest=point;}
            }
            return true;
        });
        auto launchSpeed=policy::launchVelocity(origin,{delta.x,delta.y,delta.z},nearest);
        if(!launchSpeed) return false;
        pose.velocity=*launchSpeed;
    }
    double const yaw=actor.getInterpolatedBodyRot(alpha)*std::numbers::pi/180.;
    auto const c=std::cos(yaw),s=std::sin(yaw);
    Vec axes{1,1,1};
    double scale=1;
    for(auto const& [key,expr]:*def->mActorScripts) {
        auto const& k=key.getString();
        if(k=="scale") scale=number(expr,params);
        if(k=="scalex") axes.x=number(expr,params);
        if(k=="scaley") axes.y=number(expr,params);
        if(k=="scalez") axes.z=number(expr,params);
    }
    if(!pose.position.valid() || !axes.valid() || !(scale>0 && scale<128)) return false;
    auto const unit=scale*double(actor.mScale)/16.;
    std::vector<flames::Rest> rest;
    auto finish=[&] {
        static thread_local flames::LimbPlans plans;
        auto const& plan=plans.lookup(rest);
        if(plan.half.size()==rest.size()) {
            for(size_t i=0;i<fire->size();++i) (*fire)[i].limb=unsigned(i);
            return !fire->empty();
        }
        std::vector<FireBox> boxes;
        boxes.reserve(rest.size());
        for(size_t id=0;id<plan.half.size();++id) for(size_t i=0;i<rest.size();++i) {
            if(plan.limb[i]!=int(id)) continue;
            auto b=(*fire)[i];
            b.limb=unsigned(id);
            if(auto const own=rest[i].half();own>0 && plan.half[id]>own*1.0001)
                b.half=(std::sqrt(b.x.sq())+std::sqrt(b.y.sq())+std::sqrt(b.z.sq()))*plan.half[id]/own;
            boxes.push_back(b);
        }
        *fire=std::move(boxes);
        return !fire->empty();
    };
    for(auto const& [rc,condition]:*model->mRenderControllers) {
        if(!rc || number(condition,params)==0) continue;
        auto geometry=rc->getGeometry(params);
        if(!geometry || pose.textures.size()>=16) continue;
        auto const& expected=*geometry->mDefaultBoneOrientations;
        auto matches=[&](auto const& entry){
            auto const& list=entry.second;
            return list.size()==expected.size() && std::equal(list.begin(),list.end(),expected.begin(),
                [](auto const& a,auto const& b){return a.mName->getString()==b.mName->getString();});
        };
        auto which=rigs.find(geometry->mSkeletalHierarchyIndex);
        if(which==rigs.end() || !matches(*which)) which=std::find_if(rigs.begin(),rigs.end(),matches);
        if(which==rigs.end()) continue;
        auto const& bones=which->second;
        auto const layer=unsigned(pose.textures.size());
        if(!fire) pose.textures.push_back(texture(*rc,*def,params));
        for(auto const& part:*geometry->mModelParts) {
            int const index=part.mBoneOrientationIndex;
            if(index<0 || size_t(index)>=bones.size() || part.mNeverRender || part.mCubes->empty()) continue;
            auto const& b=bones[index];
            auto const& name=b.mName->getString();
            bool visible=part.mVisible;
            for(auto const& [pattern,rule]:*rc->mPartVisibility)
                if(pattern=="*" || pattern==name) visible=number(rule,params)!=0;
            auto const& dims=*part.mTexSize;
            if(!visible || !(dims.x>0 && dims.y>0)) continue;
            auto const& p=*b.mPivot;
            auto const& matrix=*b.mMatrix->_m;
            auto transform=[&](Vec v) {
                auto row=[&](int j){return matrix[0][j]*v.x+matrix[1][j]*v.y+matrix[2][j]*v.z+matrix[3][j];};
                auto const x=row(0)*axes.x,z=row(2)*axes.z;
                return Vec{c*x+s*z,(24.-row(1))*axes.y,s*x-c*z}*unit;
            };
            Segment segment{name,transform({}),{},layer,{}};
            if(pose.parts.size()>=128 || part.mCubes->size()>128) return false;
            for(auto const& cube:*part.mCubes) {
                auto const& o=*cube.mOrigin;auto const& size=*cube.mSize;
                // v190b discards incomplete cuboids in loose modes. Keep
                // the remaining part geometry and all articulated faces.
                if(!fire && (pose.choice.loose() || !pose.choice.family)) {
                    bool complete=true;
                    for(unsigned side=0;side<6;++side) complete&=(*cube.mFaceData)[side].mFaceValid;
                    if(!complete) continue;
                    segment.sizes.push_back(Vec{size.x,size.y,size.z}*(1./16.));
                }
                auto const& cp=*cube.mCubePivot;auto const& r=*cube.mRotation;
                Vec const center{cp.x-p.x,p.y-cp.y,cp.z-p.z};
                std::array<Vec,8> points{};
                for(int n=0;n<8;++n) {
                    Vec v{o.x-p.x+((n&1)?size.x:0),p.y-o.y-((n&2)?0:size.y),o.z-p.z+((n&4)?size.z:0)};
                    points[n]=transform(rotated(v,center,{r.x,r.y,r.z}));
                    if(!points[n].valid() || points[n].sq()>4096) return false;
                }
                if(fire) {
                    auto const x=(points[1]-points[0])*.5,y=(points[2]-points[0])*.5,z=(points[4]-points[0])*.5;
                    if(x.sq()>1.e-10 && y.sq()>1.e-10 && z.sq()>1.e-10) {
                        fire->push_back({(points[0]+points[7])*.5,x,y,z});
                        rest.push_back({{o.x,o.y,o.z},{o.x+size.x,o.y+size.y,o.z+size.z},
                                        std::abs(r.x)+std::abs(r.y)+std::abs(r.z)>1.e-3});
                    }
                    if(fire->size()>=128) return finish();
                    continue;
                }
                constexpr int corners[6][3]={{6,7,2},{0,1,4},{0,1,2},{5,4,7},{4,0,6},{1,5,3}};
                for(unsigned side=0;side<6;++side) {
                    auto const& f=(*cube.mFaceData)[side];
                    if(!f.mFaceValid) continue;
                    auto [a,h,v]=corners[side];
                    Face face{{},float(f.mUV->x)/dims.x,float(f.mUV->y)/dims.y,
                                 float(f.mUVSize->x)/dims.x,float(f.mUVSize->y)/dims.y};
                    for(unsigned k=0;k<4;++k) {
                        unsigned j=(k+unsigned(f.mUvRotation))%4;
                        face.points[k]=points[a]+(points[h]-points[a])*(j==1 || j==2)+(points[v]-points[a])*(j>=2);
                    }
                    mesh::orient(face.points,(points[0]+points[7])*.5,face.u,face.w);
                    segment.faces.push_back(face);
                }
            }
            if(!segment.faces.empty()) pose.parts.push_back(std::move(segment));
        }
        // v190b captures the first model drawn for a mob, not its layers.
        if(fire && !fire->empty()) break;
    }
    return fire?finish():!pose.parts.empty();
}
struct Body {
    uint64_t id{};
    std::shared_ptr<::ActorResourceDefinition> definition;
    mesh::Mesh model;
    Dynamics simulation;
    PartFire fire;
    float normalLife(size_t i) const {return fragmentsModel?fragmentsModel->parts()[i].remaining:time;}
    std::optional<fragments::Model> fragmentsModel;
    bool fractured{};
    rules::Choice choice;
    std::vector<std::shared_ptr<mce::TexturePtr const>> textures;
    float time{};
    uint64_t lastDraw{};
    bool queued{};
};
std::vector<std::shared_ptr<Body>> active;
struct Spray {
    std::shared_ptr<::ActorResourceDefinition> definition;
    blood::Burst drops;
};
std::vector<Spray> sprays;
std::atomic_uint64_t bloodPieces{},bloodDraws{},bloodFailures{};
std::atomic_uintptr_t current{};
uintptr_t dimensionId{};
std::atomic_uint64_t separated{},visible{},submitted{},hidden{},steps{},contacts{},failed{},accepted{};
uint64_t clockTick{};
struct FirePose {uint64_t tick;std::vector<FireBox> boxes;};
std::unordered_map<uint64_t,FirePose> firePoses;
debris::native::Terrain terrain;
std::shared_ptr<Body> bindPose(Pose const& pose) {
    if(pose.textures.empty() || std::any_of(pose.textures.begin(),pose.textures.end(),[](auto const& t){return !t;})) return {};
    std::vector<std::vector<mesh::Face>> faces;
    faces.reserve(pose.parts.size());
    std::vector<mesh::Source> sources;
    std::vector<fragments::Cuboid> cubes;
    auto const& choice=pose.choice;
    auto const mode=choice.effectiveType(choice.family.has_value());
    bool const independent=mode>=1 && mode<=3;
    for(auto const& part:pose.parts) {
        auto& section=faces.emplace_back();
        section.reserve(part.faces.size());
        for(auto const& f:part.faces) {
            mesh::Face face;
            face.texture=part.surface;
            for(unsigned j=0;j<4;++j)
                face.vertices[j]={f.points[j],{},f.u+((j==1 || j==2)?f.w:0),f.v+(j>=2?f.h:0)};
            section.push_back(face);
        }
        if(independent) {
            if(section.size()!=part.sizes.size()*6) return {};
            for(size_t i=0;i<part.sizes.size();++i)
                cubes.push_back({std::span<mesh::Face const>{section}.subspan(i*6,6),part.sizes[i]});
        } else sources.push_back({part.name,part.pivot,section});
    }
    auto body=std::make_shared<Body>();
    auto const& settings=choice.settings;
    body->choice=choice;
    body->id=pose.actor;
    body->textures=pose.textures;
    body->definition=pose.definition;
    std::minstd_rand random(unsigned(body->id^(body->id>>32))^0x610edab1u);
    auto unit=[&](){return std::generate_canonical<float,24>(random);};
    if(independent) {
        auto& model=body->fragmentsModel.emplace();
        if(!model.bind(fragments::Mode(mode),cubes,settings,choice.animation.speed,unit,&patterns) ||
           !body->simulation.initialize(model.rig(),model.seeds(pose.position))) return {};
        auto const pieces=model.parts();
        body->fractured=std::adjacent_find(pieces.begin(),pieces.end(),[](auto const& a,auto const& b) {
            return a.cuboid==b.cuboid;
        })!=pieces.end();
        originalCubes+=cubes.size();
        loosePieces+=model.parts().size();
        return body;
    }
    undead::Layers layers;
    bool const layered=undead::supported(pose.presentation) && *choice.family==roles::Family::Humanoid &&
                       layers.collect(pose.presentation,sources);
    auto mapping=roles::map(*choice.family,layered?layers.sources:sources);
    if(!mapping || !mapping->bind(body->model,settings) || body->model.triangleCount()>4096) return {};
    auto seeds=body->model.seeds(pose.position);
    body->time=choice.duration(unit()).value_or(0.f);
    if(!policy::applyLaunch(body->model.rig(),seeds,pose.velocity,unit)) return {};
    if(!body->simulation.initialize(body->model.rig(),seeds)) return {};
    return body;
}
// Evaluate controllers only on the render path. The removal handler uses
// the last visible geometry and never retains a pointer to a removed actor.
bool removalTarget(Actor& a,LocalPlayer const& viewer) {
    if(&a==&viewer) return false;
    auto const type=a.getEntityTypeId();
    bool const special=type==ActorType::Creeper || type==ActorType::Dragon;
    if(!pvpEnabled && !special) return false;
    if(&a.getDimension()!=&viewer.getDimension()) return false;
    auto p=a.getFeetPos(),v=viewer.getFeetPos();
    double x=double(p.x)-v.x,y=double(p.y)-v.y,z=double(p.z)-v.z;
    return removal::eligible(pvpEnabled,special,a.isPlayer() || a.hasCategory(ActorCategory::Mob),
                              a.isInvisible(),x*x+y*y+z*z);
}
void onRemove(RemoveActorPacket const& packet) {
    auto client=ll::service::getClientInstance();
    auto* viewer=client?client->getLocalPlayer():nullptr;
    if(!viewer || current.load()!=reinterpret_cast<uintptr_t>(&viewer->getLevel())) return;
    auto* actor=viewer->getLevel().fetchEntity(*packet.mEntityId,false);
    if(!actor || !actor->hasRuntimeID()) return;
    bool const selected=removalTarget(*actor,*viewer);
    if(traceRemovals && (actor->isPlayer() || actor->hasCategory(ActorCategory::Mob)))
        ll::mod::NativeMod::current()->getLogger().info("Removal target {} invisible {} eligible {}",
            actor->getTypeName(),actor->isInvisible(),selected);
    if(!selected) return;
    auto const id=uint64_t(actor->getRuntimeID().rawID);
    std::lock_guard lock(guard);
    if(dimensionId!=reinterpret_cast<uintptr_t>(&actor->getDimension())) return;
    auto stored=snapshots.extract(id);
    if(!actor->isPlayer() && std::find(recent.begin(),recent.end(),id)!=recent.end()) return;
    if(!stored || !removal::fresh(clockTick,stored.mapped().tick)) {++missedRemoval;return;}
    auto& pose=stored.mapped().pose;
    auto const pos=actor->getPosition();
    pose.position={pos.x,pos.y,pos.z};
    if(!pose.position.valid() || active.size()>=std::max<size_t>(64,2*ruleset.limit)) return;
    if(auto body=bindPose(pose)) {
        if(actor->isPlayer()) playerDeaths.consume(id,clockTick);
        else recent[cursor++%recent.size()]=id;
        body->queued=true;
        active.push_back(std::move(body));
        ++accepted;
        ++removedEffects;
        if(traceRemovals) ll::mod::NativeMod::current()->getLogger().info(
            "Removal draw {} parts {} age {}",actor->getTypeName(),pose.parts.size(),clockTick-stored.mapped().tick);
        visible=active.size();
    }
}
using RemovalHandler=void(LegacyClientNetworkHandler::*)(NetworkIdentifier const&,RemoveActorPacket const&);
LL_TYPE_INSTANCE_HOOK(
    Removal,ll::memory::HookPriority::Normal,LegacyClientNetworkHandler,
    static_cast<RemovalHandler>(&LegacyClientNetworkHandler::$handle),void,
    NetworkIdentifier const& source,RemoveActorPacket const& packet
) {
    struct InFlight {InFlight(){++busy;}~InFlight(){--busy;}} flight;
    if(enabled && !controls::paused()) {
        try {onRemove(packet);} catch(...) {++missedRemoval;}
    }
    origin(source,packet);
}
// Defer a validated replacement until the actor pass can omit the stock model.
// Return to the stock model on the next pass if a submission fails.
LL_TYPE_INSTANCE_HOOK(
    Replace,ll::memory::HookPriority::Normal,DataDrivenRendererV2,&DataDrivenRendererV2::tryAddActor,bool,
    ::Actor& actor,std::shared_ptr<::ActorRenderer> const& renderer,::ShadowContext shadow
) {
    if(enabled && visible && actor.hasRuntimeID() &&
       (actor.getDeathTime()>0 || (actor.isPlayer() && !actor.isAlive() && actor.getHealth()<=0))) {
        std::lock_guard lock(guard);
        for(auto const& body:active) {
            if(body->id!=uint64_t(actor.getRuntimeID().rawID)) continue;
            if(body->lastDraw && clockTick<=body->lastDraw+1) {
                // A declined submission is drawn by the fallback renderer.
                // Report handled without enqueuing a second model.
                ++hidden;
                return true;
            }
            body->queued=true;
        }
    }
    auto& fire=*mOnFireActors;
    auto const before=fire.size();
    bool const handled=origin(actor,renderer,shadow);
    if(handled && fire.size()==before+1 && fire.back()==&actor && flames::replacesActor(actor))
        fire.pop_back();
    return handled;
}
LL_TYPE_INSTANCE_HOOK(
    Capture,ll::memory::HookPriority::Normal,DataDrivenRendererV2,&DataDrivenRendererV2::generateFrame,uint,
    GameplayRelatedRenderData const& data
) {
    if(!enabled || controls::paused() || !data.mContext) return origin(data);
    struct Frame {Frame(){++busy;}~Frame(){--busy;}} frame;
    std::array<Request,16> requests{};
    std::array<Request,removal::perFrame> candidates{};
    unsigned candidateCount=0;
    auto client=ll::service::getClientInstance();
    auto* viewer=client?client->getLocalPlayer():nullptr;
    std::array<Request,64> burning{};
    unsigned burningCount=0;
    unsigned count=0;
    for(auto const& entry:*mRequestedActors) {
        Actor* a=entry.mActor;
        if(!a || !a->hasRuntimeID()) continue;
        if(viewer && candidateCount<candidates.size() && removalTarget(*a,*viewer) && a->isAlive() &&
           !(a->isPlayer() && a->isSpectator())) {
            auto const id=uint64_t(a->getRuntimeID().rawID);
            std::lock_guard lock(guard);
            auto const it=snapshots.find(id);
            if(id && (it==snapshots.end()?snapshots.size()<removal::capacity:clockTick>=it->second.tick+removal::refresh))
                candidates[candidateCount++]={id,a};
        }
        if(a->isPlayer()) {
            auto const id=uint64_t(a->getRuntimeID().rawID);
            bool const alive=a->isAlive();
            bool const hiddenPlayer=a->isInvisible() || a->isSpectator();
            bool const dead=!alive && (a->getDeathTime()>0 || a->getHealth()<=0);
            std::lock_guard lock(guard);
            if(hiddenPlayer) {
                playerDeaths.consume(id,clockTick);
                snapshots.erase(id);
            } else if(alive && a->getDeathTime()==0) playerDeaths.alive(id,clockTick);
            else if(dead && count<requests.size() && playerDeaths.pending(id,clockTick)) requests[count++]={id,a};
            continue;
        }
        if(!a->hasCategory(ActorCategory::Mob) || a->isInvisible()) continue;
        ++submissions;
        if(a->isAlive() && a->getDeathTime()==0) {
            if(burningCount<burning.size() && a->isOnFire()) {
                auto const id=uint64_t(a->getRuntimeID().rawID);
                std::lock_guard lock(guard);
                auto it=firePoses.find(id);
                if(id && (it==firePoses.end() || it->second.tick!=clockTick)) burning[burningCount++]={id,a};
            }
            continue;
        }
        ++dying;
        auto const id=uint64_t(a->getRuntimeID().rawID);
        if(!id || count>=requests.size()) continue;
        std::lock_guard lock(guard);
        if(std::find(recent.begin(),recent.end(),id)==recent.end()) requests[count++]={id,a};
    }
    auto result=origin(data);
    for(unsigned i=0;i<burningCount;++i) {
        auto const [id,actor]=burning[i];
        Pose pose{};
        std::vector<FireBox> boxes;
        if(!collect(*actor,pose,data.mContext->mFrameAlpha,&boxes)) continue;
        std::lock_guard lock(guard);
        if(firePoses.size()<128 || firePoses.contains(id))
            firePoses.insert_or_assign(id,FirePose{clockTick,std::move(boxes)});
    }
    for(unsigned i=0;i<count+candidateCount;++i) {
        bool const snapshot=i>=count;
        auto const [id,actor]=snapshot?candidates[i-count]:requests[i];
        Pose pose{};pose.actor=id;
        std::string key(actor->getTypeName());
        if(key.find(':')==key.npos) key.insert(0,"minecraft:");
        pose.choice=ruleset.lookup(key);
        if(!pose.choice.enabled()) continue;
        if(pose.choice.articulated()) {
            pose.presentation=presentationFor(key);
            if(!snapshot && pose.presentation.flags && accepted.load()<16)
                ll::mod::NativeMod::current()->getLogger().info("Undead presentation {} motion {} flags {}",
                    key,pose.presentation.motion,pose.presentation.flags);
            if(undead::supported(pose.presentation) && !pose.choice.family)
                pose.choice.family=roles::Family::Humanoid;
        }
        if(!collect(*actor,pose,data.mContext->mFrameAlpha)) {if(!snapshot) ++invalid;continue;}
        std::lock_guard lock(guard);
        if(snapshot) {
            if(dimensionId==reinterpret_cast<uintptr_t>(&actor->getDimension()) &&
               (snapshots.size()<removal::capacity || snapshots.contains(id)))
                snapshots.insert_or_assign(id,Snapshot{clockTick,std::move(pose)});
            continue;
        }
        if(actor->isPlayer()) {
            if(!playerDeaths.consume(id,clockTick)) continue;
            // The removal that may follow this death must not add a second body.
            snapshots.erase(id);
        } else {
            if(std::find(recent.begin(),recent.end(),id)!=recent.end()) continue;
            recent[cursor++%recent.size()]=id;
        }
        ++captured;
        auto body=bindPose(pose);
        if(!body || !current || active.size()>=std::max<size_t>(64,2*ruleset.limit)) continue;
        if(accepted.load()<32) ll::mod::NativeMod::current()->getLogger().info(
            "Death rule {} type {} lifetime {} variance {} speed {} animation {}",key,pose.choice.type,
            pose.choice.settings.lifetime,pose.choice.settings.variance,pose.choice.animation.speed,unsigned(pose.choice.animation.type));
        body->queued=true;
        active.push_back(std::move(body));
        ++accepted;
        visible=active.size();
    }
    return result;
}
void clear() {
    snapshots.clear();
    playerDeaths.clear();
    firePoses.clear();
    active.clear();
    sprays.clear();
    recent.fill(0);
    cursor=0;
    visible=0;
    current=0;
    dimensionId=0;
}
}
bool fireBoxes(uint64_t id,std::vector<FireBox>& out) {
    if(!id || !enabled) return false;
    std::lock_guard lock(guard);
    auto it=firePoses.find(id);
    if(it==firePoses.end() || clockTick>it->second.tick+2) return false;
    out=it->second.boxes;
    return true;
}
void reset() {
    std::lock_guard lock(guard);
    clear();
}
uintptr_t levelKey() {return visible ? current.load() : 0;}
void collectRigFire(uintptr_t level,uintptr_t dimension,combustion::Session& session,
                    std::vector<smoke::Source>& sources,combustion::HeatProbe& probe) {
    if(!enabled || !visible) return;
    std::lock_guard lock(guard);
    if(!level || current!=level || !dimension || dimension!=dimensionId) return;
    for(auto& b:active) b->fire.collect(b->simulation,b->id,[&](size_t i){return b->normalLife(i);},
        b->choice.animation.speed,session,sources,probe);
}
void tick(::Dimension* dimension,uintptr_t level) {
    if(!enabled) return;
    std::lock_guard lock(guard);
    auto id=reinterpret_cast<uintptr_t>(dimension);
    if(current!=level || id!=dimensionId) clear();
    if(!dimension) return;
    current=level;
    dimensionId=id;
    worldTriangles=trianglePack && int(dimension->getDimensionId())==0;
    ++clockTick;
    playerDeaths.prune(clockTick);
    if(!snapshots.empty()) std::erase_if(snapshots,[](auto const& it){return !removal::fresh(clockTick,it.second.tick);});
    if(!firePoses.empty()) std::erase_if(firePoses,[](auto const& it){return clockTick>it.second.tick+2;});
    if(active.empty() && sprays.empty()) return;
    auto scene=terrain.begin(dimension->getBlockSourceFromMainChunkSource());
    size_t available=partCap;
    std::erase_if(sprays,[&](auto& spray) {
        auto stats=spray.drops.advance(.05,scene);
        if(stats.invalid || stats.overflow || stats.unavailable) {++bloodFailures;return true;}
        if(spray.drops.expired()) return true;
        available-=spray.drops.particles().size();
        return false;
    });
    std::erase_if(active,[&](auto const& body) {
        if(auto& model=body->fragmentsModel) model->advanceTime(.05);
        else body->time=policy::tick(body->time,.05);
        if(body->fire.tracked()) {
            if(!body->fire.advance(body->simulation,[&](size_t i){return body->normalLife(i);},.05)) return true;
        } else if(body->fragmentsModel?body->fragmentsModel->expired():policy::expired(body->time)) return true;
        auto stats=body->simulation.advance(.05,scene,{},true);
        separated+=stats.broken;
        steps+=stats.steps;
        contacts+=stats.contacts;
        if(!stats.invalid && !stats.overflow && !stats.unavailable) {
            if(stats.broken && body->choice.settings.mode==Mode::BreakableBlood && available) {
                std::minstd_rand rng(unsigned(body->id ^ (clockTick*0x9e3779b9u)));
                auto unit=[&]{return std::generate_canonical<float,24>(rng);};
                Spray spray{body->definition,{}};
                blood::Limits limits;
                limits.maxParticles=available;
                if(spray.drops.spawn(body->simulation.breaks(),body->choice.settings,unit,limits)) {
                    auto const count=spray.drops.particles().size();
                    bloodPieces+=count;
                    available-=count;
                    sprays.push_back(std::move(spray));
                }
            }
            return false;
        }
        ++failed;
        return true;
    });
    faded+=rules::fadeExcess(active,ruleset.limit,[](auto& body) {
        return rules::Resident{body->fragmentsModel?nullptr:&body->time,body->choice.animation};
    });
    visible=active.size()+sprays.size();
}
void render(uintptr_t level,Vec camera,double partial,void* context,Submit draw) {
    if(!enabled || !visible || !camera.valid() || !(partial>=0. && partial<=1.)) return;
    std::unique_lock lock(guard);
    if(!level || current!=level) return;
    auto snapshot=active;
    auto const now=clockTick;
    for(auto const& body:snapshot) {
        // Capture happens after the actor pass has queued the original.
        // Defer replacement until the next pass instead of drawing twice.
        bool const originalQueued=body->queued;
        body->queued=false;
        auto root=body->simulation.pose(0);
        if(!root || (root->position-camera).sq()>96.*96.) continue;
        std::vector<Batch> batches(body->textures.size());
        for(size_t i=0;i<batches.size();++i) {
            batches[i].texture=body->textures[i];
            batches[i].definition=body->definition;
        }
        auto emit=[&](mesh::Triangle const& triangle,Vec tint,float opacity) {
            auto& batch=batches[triangle.texture];
            batch.triangulated=body->fractured;
            if(body->fire.tracked()) tint=tint*body->fire.color(body->simulation,triangle.source);
            batch.tagged=worldTriangles;
            for(auto const& v:triangle.vertices) {
                double const light=.72+.28*std::abs(v.normal.y);
                batch.vertices.push_back({v.position,v.normal,tint*light,{v.u,v.v},opacity});
            }
        };
        auto style=[&](size_t i,float life){
            return body->fire.visual(body->simulation,i,life,body->choice);
        };
        policy::Appearance fade{};
        bool ok=body->fragmentsModel ?
            body->fragmentsModel->drawStyled(body->simulation,partial,emit,style) :
            body->model.drawScaled(body->simulation,partial,[&](auto const& triangle) {
                emit(triangle,{1,1,1},fade.alpha);
            },[&](size_t i) {
                fade=style(i,body->time);
                return fade.drawable()?fade.scale:0.f;
            });
        if(originalQueued && ok && std::any_of(batches.begin(),batches.end(),
                [](auto const& batch){return !batch.vertices.empty();})) {
            body->lastDraw=now;
            continue;
        }
        lock.unlock();
        bool drew=false;
        for(auto const& batch:batches) if(!batch.vertices.empty()) {
            if(!ok || !draw(context,batch)) {ok=false;break;}
            drew=true;
        }
        lock.lock();
        if(current!=level) break;
        if(ok && drew) {
            body->lastDraw=now;
            ++submitted;
            if(body->fractured) ++fracturedFrames;
        } else {
            body->lastDraw=0;
            if(!ok) ++drawFailures;
        }
    }
    if(current!=level || sprays.empty()) return;
    Batch particles;
    particles.definition=sprays.front().definition;
    particles.solid=true;
    for(auto const& spray:sprays) {
        if(!spray.drops.draw(partial,[&](mesh::Triangle const& triangle,Vec tint,float opacity) {
            for(auto const& v:triangle.vertices)
                particles.vertices.push_back({v.position,v.normal,tint*debris::particles::directional(v.normal),
                    {.49+.02*v.u,.49+.02*v.v},opacity});
        })) {++bloodFailures;return;}
    }
    lock.unlock();
    if(!particles.vertices.empty()) {
        if(draw(context,particles)) ++bloodDraws;
        else ++bloodFailures;
    }
}
bool start(bool breakable,float threshold,int mode,bool tagged,float intensity,bool pvp) {
    if(!std::isfinite(threshold) || !std::isfinite(intensity)) return false;
    if(mode==-1) mode=breakable?6:0;
    if(mode<0 || mode>7 || mode==5) return false;
    rules::Book next;
    next.main.type=unsigned(mode);
    next.breakForce=threshold;
    next.jointBlood=intensity;
    auto& owner=*ll::mod::NativeMod::current();
    auto const file=owner.getConfigDir()/"mob-rules.json";
    bool overrides=false;
    try {
        if(std::filesystem::exists(file)) {
            auto const data=debris::config::read(file);
            if(data.at("format")!="fABsPhysicsPro/mob-rules-v1") return false;
            auto book=rules::fromJava(data.at("client"),data.at("mobs"),data.at("animations"));
            if(!book) return false;
            if(data.contains("families")) {
                auto const& names=data.at("families");
                if(!names.is_object()) return false;
                for(auto const& [id,value]:names.items()) {
                    static constexpr std::string_view labels[]={"humanoid","player","quadruped","creeper","spider"};
                    auto name=value.get<std::string>();
                    auto it=std::find(std::begin(labels),std::end(labels),name);
                    if(it==std::end(labels) || !book->setFamily(id,roles::Family(it-labels))) return false;
                }
            }
            next=std::move(*book);
            overrides=true;
        }
    } catch(std::exception const& error) {
        owner.getLogger().error("Cannot read mob-rules.json: {}",error.what());
        return false;
    }
    if(!next.valid()) return false;
    if(next.main.type==4 && !overrides) return true;
    ruleset=std::move(next);
    configuredMode=int(ruleset.main.type);
    owner.getLogger().info("Mob rules mode {} limit {} overrides {}",configuredMode,ruleset.limit,overrides);
    trianglePack=tagged;
    if(overrides || configuredMode==2 || configuredMode==3) {
        auto& mod=*ll::mod::NativeMod::current();
        auto const dir=mod.getConfigDir()/"mob-fractures";
        patterns={};
        unsigned imported=0;
        for(unsigned i=0;i<3;++i) {
            auto const file=dir/("physics_shattered_little_"+std::to_string(i+1)+".obj");
            std::ifstream input(file,std::ios::binary|std::ios::ate);
            if(!input || input.tellg()<=0 || input.tellg()>65536) continue;
            std::string data(size_t(input.tellg()),' ');
            input.seekg(0);
            if(input.read(data.data(),std::streamsize(data.size())) && patterns.load(i,data)) ++imported;
        }
        mod.getLogger().info("Mob fracture patterns {} of 3 imported, triangle shader {}",imported,tagged);
    }
    if(!hooked) hooked=Capture::hook()>=0;
    if(hooked && !replacement) replacement=Replace::hook()>=0;
    pvpEnabled=pvp;
    std::error_code error;
    traceRemovals=std::filesystem::is_regular_file(owner.getConfigDir()/"trace-removals.enabled",error);
    if(hooked && replacement && !removeHook) removeHook=Removal::hook()>=0;
    enabled=hooked && replacement && removeHook;
    owner.getLogger().info("Removal effects active {} PvP {}",removeHook,pvpEnabled);
    return enabled;
}
bool stop() {
    enabled=false;
    if(removeHook && !Removal::unhook()) return false;
    removeHook=false;
    ll::mod::NativeMod::current()->getLogger().info("Removal effects {} without a recent pose {}",removedEffects.load(),missedRemoval.load());
    if(replacement && !Replace::unhook()) return false;
    replacement=false;
    if(hooked && !Capture::unhook()) return false;
    hooked=false;
    if(busy.load()) return false;
    reset();
    ll::mod::NativeMod::current()->getLogger().info("Mob rules faded {} over limit",faded.load());
    ll::mod::NativeMod::current()->getLogger().info("Joint particles {} draws {} failures {}",
        bloodPieces.load(),bloodDraws.load(),bloodFailures.load());
    ll::mod::NativeMod::current()->getLogger().info("Mob mode {} cubes {} parts {} fracture draws {} draw failures {}",
        configuredMode,originalCubes.load(),loosePieces.load(),fracturedFrames.load(),drawFailures.load());
    ll::mod::NativeMod::current()->getLogger().info("Death capture submitted {} dying {} captured {} invalid {} accepted {} draws {} hidden {} steps {} contacts {} dropped {} broken {}",
        submissions.load(),dying.load(),captured.load(),invalid.load(),accepted.load(),submitted.load(),hidden.load(),steps.load(),contacts.load(),failed.load(),separated.load());
    return true;
}
}
