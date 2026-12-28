#include "client/ClientPhysics.h"
#include "client/WaterPick.h"
#include "client/CameraWater.h"
#ifdef LL_PLAT_C
#include "ll/api/Versions.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/memory/Memory.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/hitresult/HitDetectSystem.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/level/BlockSource.h"
#include <array>
#include <cstdint>
#include "mc/world/level/Level.h"
#include "mc/world/phys/HitResult.h"
#include <atomic>
#include <cstring>
#include <functional>
#include <mutex>
#include <type_traits>

namespace physics_pro {
namespace {
std::mutex lifecycle;
std::atomic_bool active{};
std::atomic_bool adjustRay{};
std::atomic_uint running{};
bool systemHooked=false,vectorHooked=false;
// The manual LL hook caches its resolved target across unregister/register.
std::uintptr_t evaluateAddress{};

// MSVC x64 /Zs /d1reportSingleClassLayoutHitDetectSystem with LL 26.60.14:
// vfptr at 0; deleting dtor, reset, tick, evaluate, _evaluateType. The
// compiler reports no this-adjustment. Recheck before changing the pin.
constexpr unsigned evaluateSlot=4;
using EvaluateSignature=void (HitDetectSystem::*)(
    IClientInstance&,float,Actor&,LocalPlayer&,bool,HitResult&,HitResult&);
static_assert(std::is_same_v<decltype(&HitDetectSystem::_evaluateType),EvaluateSignature>);
static_assert(sizeof(HitDetectSystem)==1120 && alignof(HitDetectSystem)==8);
static_assert(sizeof(EvaluateSignature)==8 && sizeof(std::uintptr_t)==8);

bool compatibleLayout() {
#if defined(_WIN32) && defined(_MSC_VER) && defined(_M_X64)
    // If LL can resolve any adjacent virtual, its answer must agree with
    // the pinned compiler report. Missing thunks alone need no code scan.
    return ll::memory::getVtableIndex(&HitDetectSystem::reset).value_or(1)==1 &&
           ll::memory::getVtableIndex(&HitDetectSystem::tick).value_or(2)==2 &&
           ll::memory::getVtableIndex(&HitDetectSystem::evaluate).value_or(3)==3;
#else
    return false;
#endif
}

struct InFlight {
    InFlight(){++running;}
    ~InFlight(){--running;}
};

struct Evaluation {
    Actor const* player{};
    unsigned depth{};
    float offset{};
};
thread_local Evaluation* current=nullptr;

// Even an unrelated nested evaluation temporarily shadows its caller.
struct Scope {
    Evaluation* previous=current;
    Scope(){current=nullptr;}
    ~Scope(){current=previous;}
};
struct ClipDepth {
    Evaluation& frame;
    explicit ClipDepth(Evaluation& f):frame(f){++frame.depth;}
    ~ClipDepth(){--frame.depth;}
};

using Predicate=std::function<bool(BlockSource const&,Block const&,bool)>;
using VectorClip=HitResult (BlockSource::*)(
    Vec3 const&,Vec3 const&,bool,ShapeType,int,bool,bool,Actor*,Predicate const&,bool) const;
// The only work outside an active same-thread evaluation is the in-flight
// lifetime guard and a null check. Never invoke or retain the clip predicate.
LL_TYPE_INSTANCE_HOOK(
    VectorTrace,ll::memory::HookPriority::Normal,BlockSource,
    static_cast<VectorClip>(&BlockSource::$clip),HitResult,
    Vec3 const& a,Vec3 const& b,bool liquid,ShapeType shape,int distance,
    bool ignoreBorder,bool fullOnly,Actor* actor,Predicate const& predicate,bool stopOnLiquid
) {
    InFlight guard;
    auto call=[&]{return origin(a,b,liquid,shape,distance,ignoreBorder,fullOnly,actor,predicate,stopOnLiquid);};
    if(!current || current->depth || !current->offset || shape!=ShapeType::Outline ||
       (actor && actor!=current->player)) return call();
    ClipDepth depth(*current);
    auto from=a,to=b;
    from.y+=current->offset;
    to.y+=current->offset;
    return origin(from,to,liquid,shape,distance,ignoreBorder,fullOnly,actor,predicate,stopOnLiquid);
}

LL_TYPE_INSTANCE_HOOK(
    EvaluateTrace,ll::memory::HookPriority::Normal,HitDetectSystem,evaluateAddress,void,
    IClientInstance& client,float alpha,Actor& camera,LocalPlayer& player,bool picking,
    HitResult& solid,HitResult& liquid
) {
    InFlight guard;
    Scope scope;
    auto call=[&]{origin(client,alpha,camera,player,picking,solid,liquid);};
    if(!active.load() || controls::paused()) return call();
    auto const owner=ll::service::getClientInstance();
    if(!owner || static_cast<IClientInstance const*>(&*owner)!=&client) return call();
    if(client.getHitDetectSystem()!=this) return call();
    if(client.getLocalPlayer()!=&player) return call();
    auto* viewed=client.getCameraActor();
    if(!viewed) viewed=client.getCameraTargetActor();
    if(&camera!=&player || viewed!=&camera) return call();

    Evaluation frame;
    frame.player=&player;
    // The secondary cursor ray can point in a completely different direction
    // from the view. Java uses only the player's eye and view vector.
    if(!picking && adjustRay.load()) frame.offset=float(waterTargetOffset(player,alpha));
    current=&frame;
    call();
}

// Called with lifecycle held. Remove the scope producer before either
// consumer. Retain registration flags on failure so teardown can retry.
bool detach() {
    active=false;
    if(running.load()) return false;
    if(systemHooked && !EvaluateTrace::unhook()) return false;
    systemHooked=false;
    if(vectorHooked && !VectorTrace::unhook()) return false;
    vectorHooked=false;
    return !running.load();
}
} // namespace

bool evaluatingWaterPick() {return current!=nullptr;}

bool enableWaterPick(Level& level,bool adjust) {
    std::lock_guard lock(lifecycle);
    if(active.load()) return true;
    if(!level.isClientSide()) return false;
    auto const client=ll::service::getClientInstance();
    if(!client) return false;
    auto* player=client->getLocalPlayer();
    if(!player || &player->getLevel()!=&level) return false;
    auto* system=client->getHitDetectSystem();
    if(!system) return false;
    auto const version=ll::getLoaderVersion();
    if(!ll::isClient() || version.major!=26 || version.minor!=60 || version.patch!=14)
        return false;
    auto const inferred=ll::memory::getVtableIndex(&HitDetectSystem::_evaluateType);
    auto const slot=inferred.value_or(evaluateSlot);
    if(slot!=evaluateSlot || !compatibleLayout()) return false;

    // Copy the declared slots from this live system without patching the
    // vtable. Pass only the selected function address to LL's manual hook.
    void const* table=nullptr;
    std::memcpy(&table,static_cast<void const*>(system),sizeof(table));
    if(!table) return false;
    std::array<std::uintptr_t,evaluateSlot+1> entries{};
    std::memcpy(entries.data(),table,sizeof(entries));
    auto const address=entries[evaluateSlot];
    if(!address) return false;
    for(unsigned i=0;i<evaluateSlot;++i)
        if(entries[i]==address) return false;
    if(evaluateAddress && evaluateAddress!=address) return false;
    if((systemHooked || vectorHooked) && !detach()) return false;
    if(running.load()) return false;
    evaluateAddress=address;
    // At the default setting only the evaluation scope is needed to exclude
    // the visual camera heave. Leave all BlockSource operations untouched.
    adjustRay=adjust;
    if(adjust) {
        vectorHooked=VectorTrace::hook()>=0;
        if(!vectorHooked) return false;
    }
    systemHooked=EvaluateTrace::hook()>=0;
    if(!systemHooked) {detach();return false;}
    active=true;
    return true;
}

bool disableWaterPick() {
    std::lock_guard lock(lifecycle);
    return detach();
}
} // namespace physics_pro
#endif
