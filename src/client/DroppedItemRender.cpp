#include "DroppedItem.h"
#include "client/ClientPhysics.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/actor/ActorRenderData.h"
#include "mc/client/renderer/actor/ItemRenderer.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/item/ItemActor.h"
#include "mc/world/item/ItemStack.h"
#include <atomic>
#include <bit>
#include <map>
#include <mutex>
#include <glm/gtc/matrix_transform.hpp>
#include "mc/world/level/Level.h"
#include "BlockDebrisConfig.h"

namespace physics_pro::dropped {
namespace {
thread_local ActorRenderData* current{};
bool outer{},inner{};
std::map<std::string,double,std::less<>> depths;
Settings settings;
std::mutex lock;
Tracker tracker;
Level const* world{};
Dimension const* dimension{};
std::atomic_uint applied{},copied{},air{},wet{},pruned{};
std::atomic_uint expires{};
std::atomic_uint groups{},calls{};
LL_TYPE_INSTANCE_HOOK(Outer,ll::memory::HookPriority::Normal,ItemRenderer,&ItemRenderer::$render,
    void,BaseActorRenderContext& ctx,ActorRenderData& data) {
    struct Restore {ActorRenderData* previous;~Restore(){current=previous;}} restore{current};
    ++calls;
    current=data.mIsInUI || ctx.mIsRenderingOnMap || controls::paused() ? nullptr:&data;
    origin(ctx,data);
}
LL_TYPE_INSTANCE_HOOK(Group,ll::memory::HookPriority::Normal,ItemRenderer,&ItemRenderer::_renderItemGroup,
    void,BaseActorRenderContext& ctx,ItemActor& actor,int count,float scale,float partial,bool asIs) {
    ++groups;
    auto stock=[&]{origin(ctx,actor,count,scale,partial,asIs);};
    if(!current || current->mActor!=&actor || asIs || actor.mIsInItemFrame || !actor.hasRuntimeID() ||
       !actor.isInWorld() || !ctx.mImpl || !(scale>0.f && scale<=2.f)) return stock();
    auto& item=actor.mItem.get();
    if(item.isNull() || !item.mCount) return stock();
    auto& stack=ctx.mScreenContext.camera.worldMatrixStack.get();
    if(stack.stack->empty()) return stock();
    auto const id=actor.getRuntimeID().rawID;
    auto const type=item.getTypeName();
    auto it=depths.find(type);
    if(it==depths.end()) return stock();
    auto const age=int(actor.mAge);
    auto const frame=(uint64_t(unsigned(age))<<32)|std::bit_cast<uint32_t>(partial);
    auto& level=actor.getLevel();
    auto& dim=actor.getDimension();
    auto const onGround=actor.isOnGround(),inWater=actor.isInWater();
    std::optional<Pose> pose;
    {
        std::lock_guard guard(lock);
        if(world!=&level || dimension!=&dim) {
            tracker.clear();world=&level;dimension=&dim;
        }
        if((++expires%256)==0)
            pruned+=unsigned(tracker.retain([&](uint64_t key){return level.getRuntimeEntity(ActorRuntimeID(key),false)!=nullptr;}));
        pose=tracker.sample(id,age,frame,{it->second,int(item.mCount),float(actor.mBobOffs),partial,onGround,inWater,type},settings);
    }
    if(!pose) return stock();
    auto const& pos=*current->position;
    float const floorOffset=actor.getFeetPos().y-actor.getPosition().y;
    // The Bedrock item origin is above its feet. Keep the native mesh
    // scale and lift the first flat copy by half its extrusion thickness.
    auto const lift=pose->block?.145f:scale/16.f+.002f;
    auto const base=glm::vec3(pos.x,pos.y+floorOffset+lift,pos.z);
    if(!std::isfinite(base.x+base.y+base.z)) return stock();
    auto matrix=glm::translate(glm::mat4(1.f),base);
    matrix=glm::rotate(matrix,pose->yaw,glm::vec3(0,1,0));
    matrix=glm::rotate(matrix,pose->pitch,glm::vec3(1,0,0));
    ++applied;
    if(!onGround) ++air;
    if(inWater) ++wet;
    for(unsigned i=0;i<pose->copies;++i) {
        auto const t=pose->translations[i];
        auto copy=glm::translate(matrix,glm::vec3(t.x,t.y,t.z));
        auto scope=stack.push(false);
        *stack.getTop()._m=glm::scale(copy,glm::vec3(scale));
        origin(ctx,actor,1,scale,partial,false);
        ++copied;
    }
}
}
bool start() {
    auto& mod=*ll::mod::NativeMod::current();
    try {
        auto file=mod.getConfigDir()/"item-depths.json";
        if(!std::filesystem::exists(file)) return true;
        auto const config=debris::config::read(file);
        if(config.at("format")!="fABsPhysicsPro/item-depths-v1") return false;
        settings.enabled=config.value("itemPhysics",true);
        if(!settings.enabled) return true;
        settings.rotationSpeed=config.value("itemRotationSpeed",1.f);
        auto const& models=config.at("depths");
        if(!(settings.rotationSpeed>=0.f && settings.rotationSpeed<=2.f) || !models.is_object() || models.size()>65536) return false;
        depths.clear();
        for(auto const& [key,value]:models.items()) {
            if(!value.is_number() || key.size()>512) return false;
            double const depth=value.get<double>();
            if(!(depth>=0. && depth<=64.)) return false;
            depths.emplace(key,depth);
        }
        mod.getLogger().info("Item physics loaded {} ground depths",depths.size());
    } catch(std::exception const& e) {
        mod.getLogger().error("Invalid item-depths.json: {}",e.what());
        return false;
    }
    outer=Outer::hook()>=0;
    inner=outer && Group::hook()>=0;
    return inner;
}
bool stop() {
    if(inner && !Group::unhook()) return false;
    inner=false;
    if(outer && !Outer::unhook()) return false;
    outer=false;
    std::lock_guard guard(lock);
    tracker.clear();world=nullptr;dimension=nullptr;
    ll::mod::NativeMod::current()->getLogger().info("Drop poses {} copies {} airborne {} water {} removed {}",applied.load(),copied.load(),air.load(),wet.load(),pruned.load());
    ll::mod::NativeMod::current()->getLogger().info("Item renderer {} calls {} groups",calls.load(),groups.load());
    return true;
}
}
