#include "client/ClientPhysics.h"
#include "ItemEffects.h"
#include "ItemFragments.h"
#include "BlockDebrisConfig.h"
#include "BlockDebrisClient.h"
#include "BlockDebrisParticles.h"
#include "BlockDebrisSprites.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/game/ItemInHandRenderer.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/player/PlayerItemInUse.h"
#include "mc/world/item/Item.h"
#include <atomic>
#include <map>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace physics_pro::item_effects {
namespace {
using namespace item_fragments;
struct Sprite {
    unsigned w,h;
    std::vector<uint8_t> alpha;
    std::vector<uint32_t> rgb;
};
struct Held {std::string name;glm::mat4 matrix;unsigned tick{};};
struct Event {std::string name;Hand hand;};
struct Group {Burst burst;Sprite const* sprite;};
std::map<std::string,Sprite,std::less<>> sprites;
std::vector<Group> groups;
std::vector<Event> events;
std::array<Held,2> poses;
std::atomic_uintptr_t visible{};
std::atomic_uint64_t playerId{};
uintptr_t dimensionKey{};
bool hooked{},eatHook{},wearHook{};
std::atomic_bool enabled{};
std::mutex guard;
Settings settings;
debris::native::Terrain terrain;
std::shared_ptr<ActorResourceDefinition> resource;
unsigned now{},lastMeal{},lastBreak{},bites{},meals{},shatters{},chips{},queued{},hands{},failed{},rejected{};
std::atomic_uint draws{},failDraw{};
debris::Random rng{0x91abcd72};
float unit(){return float(rng.unit());}

} // namespace

// Record the actual mesh submission if a renderer replaced the native draw.
// The transform is column-major, eye-relative and centered on the item.
// Accept only the active local actor and an available local sprite.
extern "C" __declspec(dllexport) int fABsPhysicsPro_ObserveHeldV1(
    uint64_t actor,unsigned left,char const* name,float const* values) noexcept try {
    if(!enabled || controls::paused() || !actor || actor!=playerId || left>1 || !name || !values) return 0;
    auto const frame=glm::make_mat4(values);
    for(unsigned i=0;i<16;++i) if(!std::isfinite(values[i])) return 0;
    if(frame[0].w!=0 || frame[1].w!=0 || frame[2].w!=0 || frame[3].w!=1 ||
       !(glm::length(glm::vec3(frame[3]))<3.f)) return 0;
    for(int i=0;i<3;++i) {
        float scale=glm::length(glm::vec3(frame[i]));
        if(!(scale>.001f && scale<4.f)) return 0;
    }
    std::lock_guard lock(guard);
    if(!enabled || actor!=playerId || !sprites.contains(name)) return 0;
    poses[left]={name,frame,now};
    ++hands;
    return 1;
} catch(...) { return 0; }

namespace {
// Sample native items after grip adjustments, independently of mod load order.
LL_TYPE_INSTANCE_HOOK(HeldItem,ll::memory::HookPriority::Lowest,ItemInHandRenderer,&ItemInHandRenderer::renderItem,void,
    BaseActorRenderContext& ctx,Actor& actor,ItemStack const& item,bool json,ItemContextFlags flags,bool asIs,bool main) {
    if(enabled && !controls::paused() && (unsigned(flags)&unsigned(ItemContextFlags::FirstPersonPass)) &&
       !(unsigned(flags)&(unsigned(ItemContextFlags::Glint)|unsigned(ItemContextFlags::UIPass)|unsigned(ItemContextFlags::WorldPass))) &&
       actor.isLocalPlayer() && !item.isNull()) {
        auto const& equipped=main?actor.getCarriedItem():actor.getOffhandSlot();
        if(equipped.isNull() || equipped.getId()!=item.getId()) return origin(ctx,actor,item,json,flags,asIs,main);
        auto& stack=ctx.mScreenContext.camera.worldMatrixStack.get();
        if(!stack.stack->empty()) {
            std::lock_guard lock(guard);
            auto& pose=poses[main?0:1];
            pose={item.getTypeName(),*stack.getTop()._m,now};
            ++hands;
        }
    }
    origin(ctx,actor,item,json,flags,asIs,main);
}
bool local(Actor const* actor) {
    return enabled && !controls::paused() && actor && actor->hasRuntimeID() && playerId && uint64_t(actor->getRuntimeID().rawID)==playerId;
}
void enqueue(std::string name,Hand hand) {
    std::lock_guard lock(guard);
    if(events.size()<8 && sprites.contains(name)) events.push_back({std::move(name),hand});
}
using Meal=void(Player::*)(ItemStack const&);
LL_TYPE_INSTANCE_HOOK(Eat,ll::memory::HookPriority::Normal,Player,static_cast<Meal>(&Player::eat),void,ItemStack const& food) {
    if(local(this) && !food.isNull()) enqueue(food.getTypeName(),Hand::None);
    origin(food);
}
LL_TYPE_INSTANCE_HOOK(Damage,ll::memory::HookPriority::Normal,ItemStackBase,&ItemStackBase::hurtAndBreak,bool,
    int amount,Actor* actor) {
    if(amount<=0 || !local(actor) || isNull()) return origin(amount,actor);
    auto name=getTypeName();
    Hand const hand=this==static_cast<ItemStackBase const*>(&actor->getOffhandSlot())?Hand::Off:Hand::Main;
    bool const held=hand==Hand::Off || this==static_cast<ItemStackBase const*>(&actor->getCarriedItem()) ||
        (!actor->getCarriedItem().isNull() && name==actor->getCarriedItem().getTypeName());
    bool const result=origin(amount,actor);
    // Bedrock returns true even for wear that leaves the stack intact.
    if(held && result && (isNull() || !mCount)) enqueue(std::move(name),hand);
    return result;
}
void clear() {
    visible=0;playerId=0;dimensionKey=0;
    events.clear();groups.clear();resource.reset();poses={};
    now=lastBreak=lastMeal=0;
}
void add(Burst&& burst,Sprite const& sprite) {
    size_t count=burst.particles().size();
    for(auto const& group:groups) count+=group.burst.particles().size();
    if(count>settings.budget){++rejected;return;}
    queued+=unsigned(burst.particles().size());
    groups.push_back({std::move(burst),&sprite});
}
void emit(LocalPlayer& p,Sprite const& sprite,unsigned amount) {
    auto const& eye=p.getEyePos();
    auto const& rot=p.getRotation();
    Vec point{eye.x,eye.y,eye.z};
    auto client=ll::service::getClientInstance();
    if(!client) return;
    auto const& pos=client->getCamera().mPosition.get();
    Vec camera{pos.x,pos.y,pos.z};
    Burst burst;
    if(burst.eat({point,camera,rot.x,rot.y,amount},{},unit,settings)) add(std::move(burst),sprite);
}
void breakPixels(LocalPlayer& p,Event const& e,Sprite const& sprite) {
    auto const& sample=poses[e.hand==Hand::Main?0:1];
    if(sample.name!=e.name || now-sample.tick>5) {++rejected;return;}
    auto matrix=sample.matrix;
    glm::vec3 scale;
    for(int i=0;i<3;++i) {
        scale[i]=glm::length(glm::vec3(matrix[i]));
        if(!(scale[i]>.001f && scale[i]<4.f)) {++rejected;return;}
        matrix[i]/=scale[i];
    }
    glm::mat3 basis(matrix);
    if(glm::determinant(basis)<0){basis[0]*=-1.f;scale[0]*=-1.f;}
    auto q=glm::normalize(glm::quat_cast(basis));
    auto center=glm::vec3(matrix[3]);
    if(!(glm::length(center)<3.f)) {++rejected;return;}
    auto const& eye=p.getEyePos();
    auto corner=center-basis*(scale*.5f);
    HandPose pose{{eye.x+corner.x,eye.y+corner.y,eye.z+corner.z},{{q.x,q.y,q.z},q.w},{scale.x,scale.y,scale.z}};
    Burst b;
    if(b.shatter({e.hand,true,true,sprite.w,sprite.h,sprite.alpha,pose},{},unit,settings)){
        ++shatters;
        add(std::move(b),sprite);
    } else ++rejected;
}
}
void reset(){std::lock_guard lock(guard);clear();}
uintptr_t levelKey(){return visible.load();}
void tick(Dimension* dimension,uintptr_t level) {
    if(!enabled) return;
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    auto const id=reinterpret_cast<uintptr_t>(dimension);
    std::lock_guard lock(guard);
    if(id!=dimensionKey || !player || !dimension || !player->hasRuntimeID()) clear();
    if(!player || !dimension || !player->hasRuntimeID()) return;
    dimensionKey=id;
    playerId=uint64_t(player->getRuntimeID().rawID);
    ++now;
    if(!groups.empty()) {
        auto scene=terrain.begin(dimension->getBlockSourceFromMainChunkSource());
        std::erase_if(groups,[&](auto& g){
            auto stats=g.burst.advance(.05,scene);
            if(stats.invalid || stats.overflow || stats.unavailable) ++failed;
            return g.burst.expired();
        });
    }
    int const remaining=player->getItemUseDuration();
    if(remaining>0) {
        auto const& item=player->getSelectedItem();
        if(!item.isNull() && item.mItem && item.mItem->isFood()) {
            int const total=item.mItem->getMaxUseDuration(&item);
            auto const count=useCount(total,remaining);
            if(count) {
                auto it=sprites.find(item.getTypeName());
                if(it!=sprites.end()) {emit(*player,it->second,count);++bites;}
            }
        }
    }
    for(auto const& event:events) {
        auto const& sprite=sprites.at(event.name);
        if(event.hand==Hand::None) {
            if(lastMeal && now-lastMeal<4) continue;
            lastMeal=now;
            emit(*player,sprite,completionCount());
            ++meals;
        } else {
            if(lastBreak && now-lastBreak<3) continue;
            lastBreak=now;
            ++chips;
            emit(*player,sprite,breakCount);
            if(client->getOptions().getPlayerViewPerspective()==0) breakPixels(*player,event,sprite);
        }
    }
    events.clear();
    resource=groups.empty()?nullptr:debris::particles::definition(*player);
    visible=resource?level:0;
}
void render(uintptr_t level,double partial,void* context,ragdoll::native::Submit draw) {
    if(level!=visible) return;
    ragdoll::native::Batch batch;
    {
        std::lock_guard lock(guard);
        if(!resource || visible!=level) return;
        batch.definition=resource;
        batch.solid=true;
        for(auto const& group:groups) {
            auto const& sprite=*group.sprite;
            if(!group.burst.draw(partial,[&](mesh::Triangle const& tri,Vec,double opacity) {
                auto const& a=tri.vertices.front();
                unsigned const x=std::min(sprite.w-1,unsigned(a.u*sprite.w));
                unsigned const y=std::min(sprite.h-1,unsigned(a.v*sprite.h));
                auto const i=y*sprite.w+x;
                if(!sprite.alpha[i]) return;
                auto const c=sprite.rgb[i];
                Vec const tint{(c>>16)/255.,((c>>8)&255)/255.,(c&255)/255.};
                auto const light=debris::particles::directional(a.normal);
                static constexpr double uv[6][2]={{.49,.49},{.49,.51},{.51,.51},{.49,.49},{.51,.51},{.51,.49}};
                for(auto const& v:tri.vertices) {
                    auto const& tex=uv[batch.vertices.size()%6];
                    batch.vertices.push_back({v.position,v.normal,tint*light,{tex[0],tex[1]},opacity*sprite.alpha[i]/255.});
                }
            })) {++failDraw;return;}
        }
    }
    if(batch.vertices.empty()) return;
    if(draw(context,batch)) ++draws; else ++failDraw;
}
bool start(){
    auto& mod=*ll::mod::NativeMod::current();
    try {
        auto const json=debris::config::read(mod.getConfigDir()/"item-masks.json");
        auto const& masks=json.at("masks");
        if(json.at("format")!="fABsPhysicsPro/item-masks-v1" || !masks.is_object() || masks.size()>8192) return false;
        for(auto const& [key,m]:masks.items()) {
            Sprite sprite{m.at("width").get<unsigned>(),m.at("height").get<unsigned>(),{},{}};
            if(!sprite.w || !sprite.h || sprite.w>32 || sprite.h>32 || key.size()>512) return false;
            auto const n=sprite.w*sprite.h;
            if(m.at("alpha").size()!=n || m.at("rgb").size()!=n) return false;
            for(auto const& a:m.at("alpha")){
                if(!a.is_number_unsigned() || a>255) return false;
                sprite.alpha.push_back(a.get<uint8_t>());
            }
            for(auto const& c:m.at("rgb")){
                if(!c.is_number_unsigned() || c>0xffffff) return false;
                sprite.rgb.push_back(c.get<uint32_t>());
            }
            sprites.emplace(key,std::move(sprite));
        }
        mod.getLogger().info("Item masks loaded {}",sprites.size());
    } catch(std::exception const& e){
        mod.getLogger().error("Invalid item masks: {}",e.what());return false;
    }
    hooked=HeldItem::hook()>=0;
    eatHook=hooked && Eat::hook()>=0;
    wearHook=eatHook && Damage::hook()>=0;
    enabled=wearHook;
    return wearHook;
}
bool stop(){
    enabled=false;
    if(wearHook && !Damage::unhook()) return false;
    wearHook=false;
    if(eatHook && !Eat::unhook()) return false;
    eatHook=false;
    if(hooked && !HeldItem::unhook()) return false;
    hooked=false;
    std::lock_guard lock(guard);
    clear();
    sprites.clear();
    ll::mod::NativeMod::current()->getLogger().info("Item effects bites {} meals {} breaks {} shatters {} pieces {} hands {} drops {} failures {} draws {} rejected draws {}",
        bites,meals,chips,shatters,queued,hands,rejected,failed,draws.load(),failDraw.load());
    return true;
}
}
