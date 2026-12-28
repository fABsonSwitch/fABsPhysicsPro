#include "client/ClientPhysics.h"
#include "ThrowableEffects.h"
#include "Projectiles.h"
#include "BlockDebrisConfig.h"
#include "BlockDebrisClient.h"
#include "BlockDebrisParticles.h"
#include "BlockDebrisSprites.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/actor/v2/DataDrivenRendererV2.h"
#include "mc/deps/minecraft_renderer/game/ShadowContext.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/ActorType.h"
#include "mc/entity/components_json_legacy/ProjectileComponent.h"
#include <atomic>
#include <fstream>
#include <map>

namespace physics_pro::throwable {
namespace {
using namespace projectiles;
using Batch=ragdoll::native::Batch;
Library library;
std::array<Settings,3> settings;
struct Flying {Shot shot;bool seen{},replace{},queued{};};
struct After {Remnant visual;Kind kind;};
std::vector<After> after;
std::map<uint64_t,Flying> shots;
std::mutex guard;
std::atomic_uintptr_t visible{};
std::atomic_bool enabled{};
Dimension* dimensionKey{};
uintptr_t world{};
std::shared_ptr<ActorResourceDefinition> resource;
debris::native::Terrain terrain;
debris::Random rng{0xfd435a37u};
struct Count {unsigned observed{},hidden{},rendered{},removed{},spawned{},contacts{},drawn{};};
std::array<Count,3> totals;
unsigned failed{},limited{},hitCount{},hostCount{};
struct Contact {
    Kind kind;
    Vec hit,velocity;
    bool host;
    unsigned age{};
};
std::mutex contactGuard;
std::map<uint64_t,Contact> contacts;
bool listening{};
std::optional<Kind> kindOf(ActorType type) {
    if(type==ActorType::Snowball) return Kind::Snowball;
    if(type==ActorType::ThrownEgg) return Kind::Egg;
    if(type==ActorType::Enderpearl) return Kind::Enderpearl;
    return {};
}
// A projectile can be removed before the client receives a single movement
// update. Cache the collision point, without changing the gameplay callback.
LL_TYPE_INSTANCE_HOOK(ImpactEvent,ll::memory::HookPriority::Normal,ProjectileComponent,
    &ProjectileComponent::onHit,void,Actor& actor,HitResult const& hit) {
    if(enabled && !controls::paused() && hit && actor.hasRuntimeID()) {
        if(auto kind=kindOf(actor.getEntityTypeId())) {
            auto const id=uint64_t(actor.getRuntimeID().rawID);
            auto const& v=actor.getPosDelta();
            auto const& p=hit.mPos;
            Contact c{*kind,{p.x,p.y,p.z},{v.x,v.y,v.z},!actor.getLevel().isClientSide()};
            if(c.hit.valid() && c.velocity.sq()<256.) {
                std::lock_guard lock(contactGuard);
                if(auto it=contacts.find(id);it!=contacts.end()) {
                    if(!it->second.host || c.host)it->second=c;
                } else if(contacts.size()<128) contacts.emplace(id,c);
            }
        }
    }
    origin(actor,hit);
}
LL_TYPE_INSTANCE_HOOK(Flight,ll::memory::HookPriority::High,DataDrivenRendererV2,
    &DataDrivenRendererV2::tryAddActor,bool,Actor& actor,std::shared_ptr<ActorRenderer> const& renderer,ShadowContext shadow) {
    if(visible && actor.hasRuntimeID() && kindOf(actor.getEntityTypeId())) {
        std::lock_guard lock(guard);
        if(world==reinterpret_cast<uintptr_t>(&actor.getLevel())) {
            auto found=shots.find(actor.getRuntimeID().rawID);
            if(found!=shots.end() && !found->second.replace) found->second.queued=true;
            if(found!=shots.end() && found->second.replace) {
                ++totals[size_t(found->second.shot.kind)].hidden;
                return true;
            }
        }
    }
    return origin(actor,renderer,shadow);
}
void clear() {
    std::lock_guard lock(contactGuard);
    contacts.clear();
    visible=0;
    dimensionKey=nullptr;world=0;
    resource.reset();shots.clear();after.clear();
}
void append(Batch& batch,mesh::Triangle const& triangle,Vec tint,double alpha) {
    constexpr double uv[6][2]={{.49,.49},{.49,.51},{.51,.51},{.49,.49},{.51,.51},{.51,.49}};
    for(auto const& v:triangle.vertices) {
        auto const& t=uv[batch.vertices.size()%6];
        batch.vertices.push_back({v.position,v.normal,tint*debris::particles::directional(v.normal),{t[0],t[1]},alpha});
    }
}
}
void reset() {std::lock_guard lock(guard);clear();}
uintptr_t levelKey(){return visible.load();}
bool active(){return enabled;}
void tick(Level& level,Dimension* dimension,std::span<Actor* const> actors) {
    if(!enabled) return;
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    std::lock_guard lock(guard);
    auto const key=reinterpret_cast<uintptr_t>(&level);
    if(!player || !dimension || key!=world || dimensionKey!=dimension) clear();
    if(!player || !dimension) return;
    world=key;dimensionKey=dimension;
    {
        std::lock_guard contactLock(contactGuard);
        for(auto it=contacts.begin();it!=contacts.end();) {
            if(++it->second.age>12) it=contacts.erase(it);else ++it;
        }
    }
    for(auto& [id,f]:shots) f.seen=false;
    for(auto* actor:actors) {
        if(!actor) continue;
        auto kind=kindOf(actor->getEntityTypeId());
        if(!kind || settings[size_t(*kind)].model==Model::Classic || !actor->hasRuntimeID() ||
           !actor->isInWorld() || &actor->getDimension()!=dimension) continue;
        auto id=uint64_t(actor->getRuntimeID().rawID);
        if(shots.size()>=64 && !shots.contains(id)){++limited;continue;}
        auto const prev=actor->getInterpolatedPosition(0.f);
        auto const pos=actor->getPosition();
        Shot const shot{*kind,int32_t(id),std::max(0,int(actor->mTickCount)),{prev.x,prev.y,prev.z},{pos.x,pos.y,pos.z}};
        if(!shot.valid()) continue;
        auto [it,fresh]=shots.try_emplace(id);
        if(fresh) ++totals[size_t(*kind)].observed;
        it->second.shot=shot;
        it->second.seen=true;
    }
    if(shots.empty() && after.empty()){visible=0;resource.reset();return;}
    auto scene=terrain.begin(dimension->getBlockSourceFromMainChunkSource());
    std::erase_if(after,[&](After& a){
        auto stats=a.visual.advance(.05,scene);
        if(stats.invalid || stats.overflow || stats.unavailable) ++failed;
        totals[size_t(a.kind)].contacts+=stats.contacts;
        return a.visual.expired();
    });
    std::erase_if(shots,[&](auto const& entry){
        auto const& [id,f]=entry;
        if(f.seen || level.getRuntimeEntity(ActorRuntimeID(id),false)) return false;
        auto const kind=f.shot.kind;
        auto& cnt=totals[size_t(kind)];
        ++cnt.removed;
        auto const& cfg=settings[size_t(kind)];
        if(cfg.impact==Impact::Disappear) return true;
        if(after.size()>=16){++limited;return true;}
        Remnant r;
        auto last=f.shot;
        {
            std::lock_guard contactLock(contactGuard);
            if(auto it=contacts.find(id);it!=contacts.end()){
                auto const& c=it->second;
                if(c.kind==kind && (c.hit-last.position).sq()<256.) {
                    ++hitCount;
                    if(c.host) ++hostCount;
                    auto delta=c.velocity.sq()>1.e-10?c.velocity:last.position-last.previous;
                    last.position=c.hit;
                    last.previous=c.hit-delta;
                }
                contacts.erase(it);
            }
        }
        if(r.spawn(library,last,cfg,scene,[]{return float(rng.unit());})) {
            after.push_back({std::move(r),kind});
            ++cnt.spawned;
        } else ++failed;
        return true;
    });
    resource=debris::particles::definition(*player);
    visible=resource && (!shots.empty() || !after.empty())?key:0;
}
void render(uintptr_t key,double partial,void* context,ragdoll::native::Submit draw) {
    if(visible!=key) return;
    struct Job {Batch batch;uint64_t id;Kind kind;bool flying;};
    std::vector<Job> jobs;
    {
        std::lock_guard lock(guard);
        if(!resource || key!=visible) return;
        auto submit=[&](Kind kind,uint64_t id,bool flying,auto&& generate) {
            Batch batch;
            batch.definition=resource;
            batch.solid=true;
            batch.triangulated=triangulated(settings[size_t(kind)]);
            if(!generate([&](mesh::Triangle const& face,Vec color,double alpha){append(batch,face,color,alpha);})) {
                ++failed;return;
            }
            if(!batch.vertices.empty()) jobs.push_back({std::move(batch),id,kind,flying});
        };
        for(auto& [id,f]:shots) {
            if(!f.seen) continue;
            // The first actor pass may have queued the ordinary sprite before
            // our first world submission. Never draw both in that frame.
            if(f.queued) {f.queued=false;f.replace=true;continue;}
            submit(f.shot.kind,id,true,[&](auto emit){
                return library.flight(f.shot,settings[size_t(f.shot.kind)],partial,emit);
            });
        }
        for(auto const& a:after) submit(a.kind,0,false,[&](auto emit){return a.visual.draw(partial,emit);});
    }
    for(auto const& job:jobs) {
        bool ok=draw(context,job.batch);
        std::lock_guard lock(guard);
        if(key!=world)return;
        auto& cnt=totals[size_t(job.kind)];
        if(!ok) ++failed;
        if(job.flying) {
            if(auto it=shots.find(job.id);it!=shots.end()) it->second.replace=ok;
            if(ok) ++cnt.rendered;
        } else if(ok) ++cnt.drawn;
    }
}
bool start(){
    auto& mod=*ll::mod::NativeMod::current();
    try {
        std::ifstream data(mod.getConfigDir()/"projectiles.bin",std::ios::binary);
        if(!data || !library.read(data))return false;
        settings={};
        auto const path=mod.getConfigDir()/"projectiles.json";
        if(std::filesystem::exists(path)){
            auto json=debris::config::read(path);
            int i=0;
            for(auto name:{"snowball","egg","enderpearl"}){
                auto& cfg=settings[i++];
                if(!json.contains(name)) continue;
                auto const& record=json.at(name);
                int model=record.value("model",0),impact=record.value("impact",1);
                if(model<0 || model>2 || impact<0 || impact>2)return false;
                cfg.model=Model(model);cfg.impact=Impact(impact);cfg.shade=record.value("shade",false);
            }
        }
    } catch(std::exception const& e){
        mod.getLogger().error("Invalid projectile assets: {}",e.what());return false;
    }
    listening=ImpactEvent::hook()>=0;
    enabled=listening && Flight::hook()>=0;return enabled;
}
bool stop(){
    if(enabled && !Flight::unhook())return false;
    if(listening && !ImpactEvent::unhook())return false;
    listening=false;
    if(!enabled.exchange(false))return true;
    std::lock_guard lock(guard);
    clear();library={};settings={};
    auto& log=ll::mod::NativeMod::current()->getLogger();
    unsigned index=0;
    for(auto const& c:totals) log.info("Projectile {} observed {} hidden {} rendered {} removed {} spawned {} contacts {} draws {}",
        index++,c.observed,c.hidden,c.rendered,c.removed,c.spawned,c.contacts,c.drawn);
    log.info("Projectile collision matches {} host {}",hitCount,hostCount);
    log.info("Projectile failures {} limited {}",failed,limited);
    return true;
}
}
