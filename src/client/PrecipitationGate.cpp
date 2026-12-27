#include "client/PrecipitationGate.h"
#include "WeatherReplacement.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/deps/minecraft_renderer/objects/ViewRenderObject.h"
#include "mc/comprehensive/ParticleType.h"
#include "mc/world/level/Level.h"
#include <atomic>
#include <chrono>
#include <mutex>

namespace physics_pro {
namespace {
std::mutex guard;
WeatherReplacement snapshot;
std::atomic_bool installed{};
bool rainHook{},impactHook{};
thread_local bool replaceImpacts{};
std::atomic_uint64_t suppressed{};
std::atomic_uint pending{};
std::atomic_uint64_t frames{},replaced{},missingPack{};

uint64_t nowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

LL_TYPE_INSTANCE_HOOK(
    WeatherView,ll::memory::HookPriority::Normal,LevelRendererPlayer,
    &LevelRendererPlayer::createViewRenderObject,ViewRenderObject,ScreenContext& screen,SubClientId sub
) {
    struct Frame {Frame(){++pending;} ~Frame(){--pending;}} frame;
    // Single return preserves named return value optimization on the pinned
    // compiler. Do not copy/move a ViewRenderObject or retain any frame data.
    auto view=origin(screen,sub);
    ++frames;
    if(installed && view.mViewData->mDrawWeather) {
        std::unique_lock lock(guard,std::try_to_lock);
        if(lock && snapshot.apply(*view.mWeatherState,reinterpret_cast<uintptr_t>(mDimension),
                                  static_cast<int>(sub),nowMs())) {
            snapshot.view=reinterpret_cast<uintptr_t>(static_cast<LevelRendererCamera*>(this));
            ++replaced;
        }
    }
    return view;
}

// The player camera submits splash particles during tickRain. Scope the
// filter to that call so mod-authored drops, smoke and rain sounds survive.
LL_TYPE_INSTANCE_HOOK(
    RainTick,ll::memory::HookPriority::Normal,LevelRendererPlayer,
    &LevelRendererPlayer::$tickRain,void
) {
    struct Scope {
        bool prior=replaceImpacts;
        Scope(){++pending;replaceImpacts=false;}
        ~Scope(){replaceImpacts=prior;--pending;}
    } scope;
    if(installed) {
        std::unique_lock lock(guard,std::try_to_lock);
        if(lock) replaceImpacts=snapshot.ownsView(reinterpret_cast<uintptr_t>(mDimension),
            reinterpret_cast<uintptr_t>(static_cast<LevelRendererCamera*>(this)),nowMs());
    }
    origin();
}
LL_TYPE_INSTANCE_HOOK(
    RainImpact,ll::memory::HookPriority::Normal,Level,&Level::$addParticle,Particle*,
    ParticleType id,Vec3 const& pos,Vec3 const& dir,int data,CompoundTag const* tag,bool global
) {
    if(replaceImpacts && id==ParticleType::RainSplash && !global) {
        ++suppressed;
        return nullptr;
    }
    return origin(id,pos,dir,data,tag,global);
}
}

bool enablePrecipitationGate() {
    if(installed) return true;
    if(!rainHook) rainHook=RainTick::hook()>=0;
    if(!impactHook && rainHook) impactHook=RainImpact::hook()>=0;
    if(rainHook && impactHook) installed=WeatherView::hook()>=0;
    if(!installed) {
        if(impactHook && RainImpact::unhook()) impactHook=false;
        if(rainHook && RainTick::unhook()) rainHook=false;
    }
    return installed;
}

void updatePrecipitationGate(Dimension* dimension,bool ready) {
    if(!installed) return;
    WeatherReplacement next{};
    if(dimension && ready) {
        if(auto client=ll::service::getClientInstance()) {
            static HashedString const rain("fabsphysicspro:rain_streak");
            static HashedString const snow("fabsphysicspro:snow_flake");
            static HashedString const dust("fabsphysicspro:desert_dust");
            auto& pack=client->getMinecraftGame_DEPRECATED().getParticleEffectGroup();
            if(pack.getParticleEffectInfo(rain) && pack.getParticleEffectInfo(snow) &&
               pack.getParticleEffectInfo(dust)) {
                next={reinterpret_cast<uintptr_t>(dimension),nowMs(),static_cast<int>(client->getClientSubId()),true};
            } else ++missingPack;
        }
    }
    std::lock_guard lock(guard);
    if(next.complete && next.dimension==snapshot.dimension && next.client==snapshot.client)
        next.view=snapshot.view;
    snapshot=next;
}

bool disablePrecipitationGate() {
    updatePrecipitationGate(nullptr,false);
    if(installed && !WeatherView::unhook()) return false;
    installed=false;
    if(impactHook && !RainImpact::unhook()) return false;
    impactHook=false;
    if(rainHook && !RainTick::unhook()) return false;
    rainHook=false;
    return pending.load()==0;
}

PrecipitationGateStats precipitationGateStats() {
    return {frames.load(),replaced.load(),missingPack.load(),suppressed.load()};
}
}
