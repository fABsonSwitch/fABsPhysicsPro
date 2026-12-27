#include "Wearables.h"
#include "ClothAssignments.h"
#include "BlockDebrisConfig.h"
#include "BlockDebrisClient.h"
#include "BlockDebrisWindClient.h"
#include "BlockDebrisParticles.h"
#include "BlockDebrisSprites.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/client/renderer/actor/ActorTextureInfo.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/shared_types/legacy/actor/ArmorSlot.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/item/Item.h"
#include "mc/client/world/actor/animation/ClientAnimationComponent.h"
#include "mc/world/actor/animation/BoneOrientation.h"
#include "mc/world/actor/RenderParams.h"
#include "mc/client/model/models/DataDrivenGeometry.h"
#include "mc/client/model/models/DataDrivenModel.h"
#include "mc/client/model/geom/ModelPart.h"
#include "mc/client/model/geom/Cube.h"
#include "mc/client/renderer/controller/RenderController.h"
#include <glm/gtc/quaternion.hpp>
#include <atomic>
#include "mc/deps/core/file/PathView.h"

namespace physics_pro::wearables {
namespace {
using namespace cloth;
namespace a=cloth::assignments;
using Batch=ragdoll::native::Batch;
struct Piece {a::Wearable mesh;std::string path;};
struct Slot {
    Simulation sim;
    Pose last,now;
    bool live{},dynamic{},seen{},sneaking{};
    std::shared_ptr<mce::TexturePtr const> texture;
    std::shared_ptr<ActorResourceDefinition> model;
};
struct Part {Pose pose;Box box;};
using Rig=std::map<std::string,Part,std::less<>>;
struct PlayerState {
    Rig rig;
    std::map<std::pair<std::string,std::string>,Slot> slots;
};
std::map<uint64_t,PlayerState> states;
std::map<std::string,Piece,std::less<>> pieces;
a::Book book;
a::Catalog catalog;
Visibility settings;
bool smooth{};
std::atomic_bool enabled{};
uintptr_t world{};
Dimension* dimensionKey{};
std::atomic_uintptr_t visible{};
std::mutex guard;
debris::native::Terrain terrain;
struct Stats {uint64_t ticks{},rigs{},steps{},touches{},terrain{},wind{},hidden{},missing{},frames{},failed{};} stats;
void clear(){visible=0;world=0;dimensionKey=nullptr;states.clear();}

// Snapshot the player's posed model on the client thread. Matrices carry
// model-space pixel translations. Body yaw and the feet origin are separate.
Rig snapshot(Player& player,Vec feet) {
    Rig out;
    auto* anim=player.mAnimationComponent.get();
    if(!anim)return out;
    auto const& rigs=*anim->mBoneOrientations;
    double const yaw=player.getInterpolatedBodyRot(1.f)*std::numbers::pi/180.;
    double const c=std::cos(yaw),s=std::sin(yaw),scale=double(player.mScale);
    for(auto const& [index,bones]:rigs) {
        for(auto const& b:bones) {
            std::string name=b.mName->getString();
            if(name=="rightarm")name="rightArm";
            if(name=="leftarm")name="leftArm";
            if(name=="rightleg")name="rightLeg";
            if(name=="leftleg")name="leftLeg";
            if(name!="body" && name!="head" && name!="leftArm" && name!="rightArm" &&
               name!="leftLeg" && name!="rightLeg")continue;
            auto const& m=*b.mMatrix->_m;
            auto axis=[&](int i){return glm::dvec3{c*m[i][0]+s*m[i][2],-double(m[i][1]),s*m[i][0]-c*m[i][2]};};
            auto x=axis(0),y=axis(1),z=axis(2),o=axis(3);
            Vec sizes{glm::length(x),glm::length(y),glm::length(z)};
            if(!(sizes.x>.01 && sizes.y>.01 && sizes.z>.01))continue;
            auto q=glm::normalize(glm::quat_cast(glm::dmat3(x/sizes.x,y/sizes.y,z/sizes.z)));
            Pose pose{feet+Vec{o.x,24.+o.y,o.z}*(scale/16.),{{q.x,q.y,q.z},q.w},sizes*scale};
            Box bounds{{-.25,0.,-.125},{.25,.75,.125}};
            if(name=="head")bounds={{-.25,-.50,-.25},{.25,0.,.25}};
            else if(name!="body")bounds={{-.125,0.,-.125},{.125,.75,.125}};
            if(pose.valid() && (pose.origin-feet).sq()<12. && bounds.valid())out.try_emplace(name,Part{pose,bounds});
        }
        if(out.size()>=6)break;
    }
    return out;
}
}
void colliders(Player& player,Vec feet,std::vector<cloth::Collider>& out) {
    auto rig=snapshot(player,feet);
    for(auto const* name:{"head","body","rightArm","leftArm","rightLeg","leftLeg"}) {
        auto it=rig.find(name);
        if(it==rig.end())continue;
        auto const& part=it->second;
        out.push_back({part.pose,part.pose,part.box});
    }
}
void reset(){std::lock_guard lock(guard);clear();}
uintptr_t levelKey(){return visible.load();}
void tick(Level& level,Dimension* dimension,WeatherConfig const& weather,WindDomain& field) {
    if(!enabled)return;
    auto client=ll::service::getClientInstance();
    auto* local=client?client->getLocalPlayer():nullptr;
    std::lock_guard lock(guard);
    auto const key=reinterpret_cast<uintptr_t>(&level);
    if(!dimension || !local || world!=key || dimensionKey!=dimension)clear();
    if(!dimension || !local)return;
    ++stats.ticks;
    world=key;dimensionKey=dimension;
    auto p=local->getFeetPos();
    Vec camera{p.x,p.y,p.z};
    auto scene=terrain.begin(dimension->getBlockSourceFromMainChunkSource());
    auto group=client->getTextureGroup();
    debris::wind::Reader wind(*local,dimension,weather,field);
    for(auto& [id,state]:states)for(auto& [tag,slot]:state.slots)slot.seen=false;
    size_t active=0;
    level.forEachPlayer([&](Player& player) {
        bool self=&player==local;
        if(!group || !player.hasRuntimeID() || &player.getDimension()!=dimension || player.isSpectator() ||
           player.isInvisible() || !player.isAlive() || (self && client->getOptions().getPlayerViewPerspective()==0))return true;
        a::Actor target;
        target.local=self;
        if(!self)target.playerName=player.getRealName();
        if(!book.resolve(target))return true;
        auto pos=player.getFeetPos();
        Vec feet{pos.x,pos.y,pos.z};
        if(!feet.valid() || !debris::native::position(feet) || (feet-camera).sq()>128.*128.)return true;
        Visibility view=settings;
        a::Names armor;
        static constexpr char const* names[]={"head","chest","legs","feet"};
        for(int i=0;i<4;++i) {
            auto const& stack=player.getArmor(SharedTypes::Legacy::ArmorSlot(i));
            if(stack.isNull())continue;
            armor.emplace_back(names[i]);
            if(i==1)view.hasElytra=stack.getTypeName()=="minecraft:elytra";
        }
        auto plan=book.plan(target,catalog,view,camera,feet,armor);
        if(plan.layers.empty()){++stats.hidden;return true;}
        auto rig=snapshot(player,feet);
        if(!rig.contains("body")) {
            ++stats.missing;
            auto body=playerBody(feet,player.getInterpolatedBodyRot(1.f));
            body.scale={1,1,1};
            body.origin=feet+Vec{0,player.isSneaking()?1.25:1.5,0};
            rig.emplace("body",Part{body,{{-.25,0.,-.125},{.25,.75,.125}}});
        }
        ++stats.rigs;
        auto model=debris::particles::definition(player);
        if(!model)return true;
        auto& state=states[uint64_t(player.getRuntimeID().rawID)];
        std::vector<Box> boxes;
        scene.visit({feet-Vec{1.5,.5,1.5},feet+Vec{1.5,2.5,1.5}},[&](Box b){if(boxes.size()<256)boxes.push_back(b);});
        for(auto const& layer:plan.layers) {
            if(active>=16)break;
            auto const& piece=pieces.at(layer.name);
            auto const& rules=piece.mesh.rules;
            auto it=rig.find(layer.part);
            auto const source=a::textureSource(rules);
            if(it==rig.end() || !rules.allowed(layer.part) || source==a::TextureSource::Unsupported || rules.category=="Elytra") {
                ++stats.missing;continue;
            }
            std::shared_ptr<mce::TexturePtr const> tex;
            if(source==a::TextureSource::PlayerSkin) {
                // Resolve each player's current body texture independently, including after skin changes.
                auto const& map=*model->mTextureMap;
                auto entry=map.find("default");
                if(player.mAnimationComponent->mRenderParams->mActor==&player && entry!=map.end()) {
                    auto const& handle=entry->second.mTexturePtrs->mColorTexture.get();
                    if(handle.mResourceLocationPtr) tex=std::make_shared<mce::TexturePtr>(handle);
                }
            } else if(group) {
                auto handle=group->getTexture(::ResourceLocation{Core::PathView(piece.path.c_str())},false,std::nullopt,cg::TextureSetLayerType::Color);
                tex=std::make_shared<mce::TexturePtr>(handle);
            }
            if(!tex || !tex->mClientTexture || tex->mClientTexture->mIsMissingTexture!=IsMissingTexture::No ||
               !(unsigned(tex->mClientTexture->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit))) {
                ++stats.missing;continue;
            }
            auto& slot=state.slots[{layer.part,layer.name}];
            auto const pose=it->second.pose;
            bool fresh=!slot.live || slot.dynamic!=layer.dynamic || (pose.origin-slot.now.origin).sq()>9.;
            slot.last=fresh?pose:slot.now;slot.now=pose;
            slot.dynamic=layer.dynamic;
            if(layer.dynamic) {
                if(fresh && !slot.sim.initialize(piece.mesh.cloth,pose)){++stats.failed;continue;}
                std::vector<Collider> parts;
                for(auto const& [name,part]:rig) {
                    if(a::contains(rules.ignoreParts,name))continue;
                    auto old=state.rig.find(name);
                    parts.push_back({fresh || old==state.rig.end()?part.pose:old->second.pose,part.pose,part.box});
                }
                Frame frame{pose,parts,boxes};
                frame.localPlayer=self;
                frame.underwater=player.isInWater();
                frame.changeInstantly=slot.sneaking!=player.isSneaking();
                slot.sneaking=player.isSneaking();
                if(auto effect=wind.state()) {
                    auto at=pose.apply(piece.mesh.cloth->nodes().front().position);
                    auto dir=wind.direction(int(std::floor(at.x)),int(std::floor(at.y)),int(std::floor(at.z)));
                    frame.windDirection={dir.x,0.,dir.z};
                    frame.windStrength=effect->physicalStrength;
                    if(frame.windStrength>0)++stats.wind;
                }
                if(!slot.sim.step(frame)){++stats.failed;continue;}
                ++stats.steps;
                stats.touches+=slot.sim.stats().bodyContacts;stats.terrain+=slot.sim.stats().worldContacts;
            }
            slot.model=model;
            slot.texture=std::move(tex);
            slot.live=slot.seen=true;
            ++active;
        }
        state.rig=std::move(rig);
        return true;
    });
    for(auto& [id,state]:states)std::erase_if(state.slots,[](auto const& s){return !s.second.seen;});
    std::erase_if(states,[](auto const& s){return s.second.slots.empty();});
    visible=active?key:0;
}

void render(uintptr_t key,double partial,void* context,ragdoll::native::Submit draw) {
    if(visible!=key || !(partial>=0 && partial<=1))return;
    std::vector<Batch> batches;
    {
        std::lock_guard lock(guard);
        if(visible!=key)return;
        for(auto const& [id,state]:states)for(auto const& [tag,slot]:state.slots) {
            Batch batch;
            batch.definition=slot.model;batch.texture=slot.texture;batch.triangulated=true;
            auto const& piece=pieces.at(tag.second).mesh;
            auto pose=interpolate(slot.last,slot.now,partial);
            auto const textureSource=a::textureSource(piece.rules);
            auto emit=[&](mesh::Triangle const& face,Vec color,double alpha){
                for(auto const& v:face.vertices)
                    batch.vertices.push_back({v.position,v.normal,color*debris::particles::directional(v.normal),
                        {std::clamp(double(v.u),0.,1.),a::textureV(textureSource,v.v)},alpha});
            };
            bool ok=slot.dynamic?slot.sim.draw(partial,emit,smooth,0,&pose):drawStatic(*piece.cloth,pose,emit);
            if(ok && piece.player)ok=drawStatic(*piece.player,pose,emit);
            if(ok)batches.push_back(std::move(batch));else ++stats.failed;
        }
    }
    for(auto const& batch:batches) {
        bool ok=draw(context,batch);
        std::lock_guard lock(guard);
        if(ok)++stats.frames;else ++stats.failed;
    }
}
bool start() {
    auto& mod=*ll::mod::NativeMod::current();
    try {
        auto base=mod.getConfigDir();
        auto config=debris::config::read(base/"physics_cloth_config.json");
        if(!book.read(config))return false;
        settings={};smooth=config.value("smooth",false);
        settings.forceArmor=config.value("forceArmor",false);
        settings.range=config.value("range",48.);
        if(!(settings.range>=0. && settings.range<=128.))return false;
        auto folder=base/"cloth";
        if(!std::filesystem::is_directory(folder))return true;
        for(auto const& file:std::filesystem::directory_iterator(folder)) {
            if(!file.is_regular_file() || file.path().extension()!=".json")continue;
            auto stem=file.path().stem().string();
            if(stem.empty() || stem.size()>80 || stem.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=stem.npos)return false;
            Piece piece;
            if(pieces.size()>=128 || !piece.mesh.read(debris::config::read(file.path())))return false;
            piece.path="textures/fpp/cloth/"+stem;
            auto name=piece.mesh.name;
            if(!catalog.emplace(name,piece.mesh.rules).second)return false;
            pieces.emplace(name,std::move(piece));
        }
        enabled=!pieces.empty();
        mod.getLogger().info("Wearable cloth models {}",pieces.size());
        return true;
    } catch(std::exception const& e) {
        mod.getLogger().error("Invalid wearable cloth: {}",e.what());return false;
    }
}
void stop() {
    std::lock_guard lock(guard);
    if(enabled) ll::mod::NativeMod::current()->getLogger().info(
        "Cloth ticks {} rigs {} steps {} body {} terrain {} wind {} hidden {} missing {} draws {} failures {}",
        stats.ticks,stats.rigs,stats.steps,stats.touches,stats.terrain,stats.wind,stats.hidden,stats.missing,stats.frames,stats.failed);
    enabled=false;clear();pieces.clear();catalog.clear();book={};stats={};
}
}
