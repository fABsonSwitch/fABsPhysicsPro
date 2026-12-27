#include "client/PrecipitationGate.h"
#include "WeatherReplacement.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/deps/minecraft_renderer/objects/ViewRenderObject.h"
#include <atomic>
#include <chrono>
#include <mutex>

namespace physics_pro {
namespace {
std::mutex guard;
WeatherReplacement snapshot;
std::atomic_bool installed{};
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
                                  static_cast<int>(sub),nowMs())) ++replaced;
    }
    return view;
}
}

bool enablePrecipitationGate() {
    if(!installed) installed=WeatherView::hook()>=0;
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
    snapshot=next;
}

bool disablePrecipitationGate() {
    updatePrecipitationGate(nullptr,false);
    if(installed && !WeatherView::unhook()) return false;
    installed=false;
    return pending.load()==0;
}

PrecipitationGateStats precipitationGateStats() {
    return {frames.load(),replaced.load(),missingPack.load()};
}
}
