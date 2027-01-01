#include "client/SnowCameraClip.h"
#ifdef LL_PLAT_C
#include "SnowCamera.h"
#include "SnowUpdates.h"
#include "client/SnowReader.h"
#include "ll/api/Versions.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/memory/Memory.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/ecs/WeakEntityRef.h"
#include "mc/deps/minecraft_camera/CameraAPIComponent.h"
#include "mc/deps/minecraft_camera/ICameraAPI.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/dimension/Dimension.h"
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>

namespace physics_pro {
namespace {
namespace st=snow_terrain;
using Point=st::Point;
using ClipResult=std::optional<Vec3>;
using ClipSignature=ClipResult (ICameraAPI::*)(glm::vec3 const&,glm::vec3 const&);
static_assert(std::is_same_v<decltype(&ICameraAPI::clip),ClipSignature>);
static_assert(sizeof(ICameraAPI)==8 && sizeof(ClipSignature)==8);

struct Frame {
    uintptr_t api{},level{},dimension{},local{};
    std::thread::id thread{};
    st::Style style{};
    std::optional<st::SnowModulation> modulation;
    bool adjust=false;
    uint64_t revision{};
    std::shared_ptr<st::Snapshot const> tracks;
};
std::atomic<std::shared_ptr<Frame const>> current{};
std::atomic_uint inFlight{};
std::mutex lifecycle,telemetry;
SnowCameraClipStats stats{};
uintptr_t clipAddress{};
bool installed=false;

struct Flight {
    Flight(){++inFlight;}
    ~Flight(){--inFlight;}
};

template<class T> Point point(T const& p){return {p.x,p.y,p.z};}
template<class T> uintptr_t id(T const* value){return reinterpret_cast<uintptr_t>(value);}
Point delta(Point a,Point b){for(int i=0;i<3;++i) a[i]-=b[i];return a;}
double norm(Point p){return std::hypot(p[0],p[1],p[2]);}
Point along(Point a,Point direction,double t) {
    for(int i=0;i<3;++i) a[i]+=direction[i]*t;
    return a;
}

// Filter by the exact active interface object, local target, client thread and
// third-person option before taking any world reads. Never intercept block picks.
ClipResult evaluate(Frame const& f,Point a,Point b,ClipResult const& original) {
    auto const client=ll::service::getClientInstance();
    if(!client) return original;
    int const mode=client->getOptions().getPlayerViewPerspective();
    {
        std::lock_guard guard(telemetry);
        stats.perspective=mode;
        if(mode!=1 && mode!=2) return original;
        ++stats.thirdPerson;
        stats.from=a;stats.to=b;
    }
    auto* local=client->getLocalPlayer();
    if(!local || id(local)!=f.local || !local->isInWorld() || id(&local->getLevel())!=f.level ||
       id(&local->getDimension())!=f.dimension || client->getCameraTargetActor()!=local) return original;
    Point const eye=point(local->getEyePos());
    {
        std::lock_guard guard(telemetry);
        ++stats.localTarget;
        stats.eye=eye;
    }
    Point const ray=delta(b,a);
    double const length=norm(ray);
    if(!(length>.1 && length<=6. && norm(delta(a,eye))<=1.5)) return original;
    double const vanilla=original ? norm(delta(point(*original),a)) : length;
    if(!(vanilla>0. && vanilla<=length+.001)) return original;
    if(original && !(norm(delta(point(*original),along(a,ray,vanilla/length)))<=.01)) return original;
    auto& level=local->getDimension().getBlockSourceFromMainChunkSource();
    int const low=level.getMinHeight(),high=level.getMaxHeight();
    auto read=[&](st::Cell key)->std::optional<st::Input> {
        if(key[1]<low || key[1]>=high) return st::Input{};
        BlockPos const pos{key[0],key[1],key[2]};
        if(!level.hasChunksAt(pos,0,false)) return {};
        auto const s=st::readSnow(level,pos,level.getBlock(pos),f.style.snowyGround);
        return st::Input{s.layers,s.layers ? f.tracks->find(key) : nullptr};
    };
    auto const result=st::snowCameraRay(a,ray,vanilla,f.style,read,f.modulation ? &*f.modulation : nullptr);
    {
        std::lock_guard guard(telemetry);
        ++stats.eligible;
        stats.blocked+=original.has_value();
        stats.vanillaDistance=vanilla;
        stats.snowDistance=result.distance;
        if(!result.complete) return original;
        ++stats.complete;
        if(!result.hit) return original;
        ++stats.hits;
        if(!(result.distance+.0001<vanilla)) return original;
        ++stats.shorter;
        if(!f.adjust) return original;
        ++stats.adjusted;
    }
    auto const p=along(a,ray,result.distance/length);
    return Vec3{float(p[0]),float(p[1]),float(p[2])};
}

LL_TYPE_INSTANCE_HOOK(SnowClipHook,ll::memory::HookPriority::Normal,ICameraAPI,clipAddress,
                      ClipResult,glm::vec3 const& a,glm::vec3 const& b) {
    Flight guard;
    auto result=origin(a,b);
    auto const frame=current.load();
    if(!frame) return result;
    {
        std::lock_guard lock(telemetry);
        ++stats.calls;
        if(id(this)!=frame->api) return result;
        ++stats.owned;
        if(frame->thread!=std::this_thread::get_id()) {++stats.otherThread;return result;}
    }
    try {return evaluate(*frame,point(a),point(b),result);}
    catch(...) {std::lock_guard lock(telemetry);++stats.errors;return result;}
}

// Pinned x64 ICameraAPI has a deleting destructor followed by its virtual
// functions. Refuse any disagreement with LL's thunk-index inspection.
uintptr_t resolve(ICameraAPI const* api) {
#if defined(_MSC_VER) && defined(_M_X64)
    constexpr unsigned slot=14;
    if(ll::memory::getVtableIndex(&ICameraAPI::clip).value_or(slot)!=slot ||
       ll::memory::getVtableIndex(&ICameraAPI::getViewportSize).value_or(slot-1)!=slot-1 ||
       ll::memory::getVtableIndex(&ICameraAPI::isInWall).value_or(slot+1)!=slot+1) return 0;
    void const* table=nullptr;
    std::memcpy(&table,static_cast<void const*>(api),sizeof(table));
    if(!table) return 0;
    std::array<uintptr_t,slot+2> entries{};
    std::memcpy(entries.data(),table,sizeof(entries));
    for(unsigned i=0;i<entries.size();++i)
        if(i!=slot && entries[i]==entries[slot]) return 0;
    return entries[slot];
#else
    return 0;
#endif
}
}

bool startSnowCameraClip(Level& level,st::Style style,bool adjust,st::SnowModulation const* modulation) {
    std::lock_guard lock(lifecycle);
    auto old=current.exchange(nullptr);
    {std::lock_guard guard(telemetry);++stats.ticks;}
    if(!style.valid() || !level.isClientSide() || (modulation && !modulation->matches(style.resolution()))) return false;
    auto const version=ll::getLoaderVersion();
    if(!ll::isClient() || version.major!=26 || version.minor!=60 || version.patch!=14) return false;
    auto const client=ll::service::getClientInstance();
    if(!client) return false;
    auto* local=client->getLocalPlayer();
    if(!local || !local->isInWorld() || &local->getLevel()!=&level) return false;
    auto const entity=client->getCameraEntity().lock();
    if(!entity) return false;
    auto const component=entity->tryGetComponent<CameraAPIComponent>();
    auto const* global=entity->getRegistry().ctx().find<CameraAPIComponent>();
    auto const* api=component ? component->mApi.get() : nullptr;
    {
        std::lock_guard guard(telemetry);
        ++stats.cameraEntities;
        if(api) ++stats.entityApis;
        if(global && global->mApi.get()) {
            ++stats.globalApis;
            if(!api) api=global->mApi.get();
        }
    }
    if(!api) return false;
    if(!installed || !old || old->api!=id(api)) {
        auto const target=resolve(api);
        if(!target || (clipAddress && clipAddress!=target)) return false;
        if(!installed) {
            clipAddress=target;
            installed=SnowClipHook::hook()>=0;
            std::lock_guard guard(telemetry);
            if(!installed) {++stats.failed;return false;}
            ++stats.installed;
        }
    }
    auto frame=std::make_shared<Frame>();
    frame->api=id(api);
    frame->local=id(local);
    frame->level=id(&level);
    frame->dimension=id(&local->getDimension());
    frame->thread=std::this_thread::get_id();
    frame->style=style;
    if(modulation) frame->modulation=*modulation;
    frame->adjust=adjust;
    auto const* snow=fABsPhysicsPro_GetSnowApi(FPP_SNOW_ABI_V1);
    if(!snow) return false;
    auto const size=snow->copy(nullptr,0,&frame->revision);
    if(size>FPP_SNOW_MAX_BLOCKS_V1) return false;
    if(old && old->dimension==frame->dimension && old->revision==frame->revision) frame->tracks=old->tracks;
    else {
        std::vector<FppSnowBlockV1> records(size);
        if(size && snow->copy(records.data(),size,&frame->revision)!=size) return false;
        auto tracks=std::make_shared<st::Snapshot>();
        if(!tracks->assign(records)) return false;
        frame->tracks=std::move(tracks);
    }
    current.store(std::move(frame));
    return true;
}

// A replay transition can happen inside an export tick. Forget the old
// world without asking the loader to change hooks while workers are active.
void suspendSnowCameraClip() { current.store(nullptr); }

bool stopSnowCameraClip() {
    std::lock_guard lock(lifecycle);
    current.store(nullptr);
    if(inFlight.load()) return false;
    if(installed && !SnowClipHook::unhook()) return false;
    installed=false;
    return !inFlight.load();
}

SnowCameraClipStats snowCameraClipStats() {
    std::lock_guard guard(telemetry);
    return stats;
}
}
#endif
