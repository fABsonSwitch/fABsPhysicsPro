#include "BoatRegistry.h"
#include "client/PlaybackClient.h"
#include "ReplayView.h"
#include "ReplayWeather.h"
#include "ReplayPrecipitation.h"
#include <bit>
#include "client/OceanCell.h"
#include <chrono>
#include <filesystem>
#include "RagdollCapture.h"
#include "client/ItemEffects.h"
#include "client/ThrowableEffects.h"
#include "client/Wearables.h"
#include "client/Vegetation.h"
#include "client/SmokeClient.h"
#include "client/FireClient.h"
#include "client/Banners.h"
#include "client/Leads.h"
#include "client/Fishing.h"
#include "client/PhysicsMenu.h"
#include "client/PhysicsControls.h"
#include "client/ClientPhysics.h"
#include "mc/client/renderer/chunks/RenderChunkCoordinator.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "PerformanceConfig.h"
#include "LiveSettings.h"
#include "client/BlockDebrisClient.h"
#include "client/BlockDebrisAudio.h"
#include "client/BlockDebrisEffectsClient.h"
#include "client/BlockDebrisGrabInput.h"
#include "client/BlockDebrisWindClient.h"
#include "client/WeatherParticles.h"
#include "client/ReplayOceanDraw.h"
#include "BlockDebrisWater.h"
#include "client/BlockDebrisMiningClient.h"
#include "client/MiningProbe.h"
#include "client/BlockDebrisRender.h"
#include "BoatWater.h"
#include "OceanTessellator.h"
#include "client/SnowReader.h"
#include "ll/api/event/world/BlockChangedEvent.h"
#include "WeatherScene.h"
#include "client/RippleEmitter.h"
#include "client/BlastSpray.h"
#include "SplashBlockQuery.h"
#include "WindDomain.h"
#include "WindAudio.h"
#include "SnowRenderer.h"
#include "SnowCameraClip.h"
#include "SnowModulation.h"
#include "PrecipitationGate.h"
#include "client/Effects.h"
#include "client/CameraWater.h"
#include "client/WaterPick.h"
#include "client/BoatRender.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/deps/audio/ServerSoundHandle.h"
#include "mc/client/sound/SoundEngine.h"
#include <deque>
#include "ll/api/event/EventBus.h"
#include "ll/api/event/client/ClientExitLevelEvent.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/ActorType.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/Weather.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"
#include <random>
#include <mutex>

#include <windows.h>
#include "client/OceanSelection.h"

namespace physics_pro {
namespace {
ll::event::ListenerPtr subscription, exitSubscription;
std::mutex sceneGuard;
WaterContacts contacts;
BoatWater ocean;
ClientEffects settings{};
bool pickAttempted{};
bool pendingWaterMesh{};
// Optional single-player render-view throughput. Counts world views, not GPU presents.
bool logViews{};
struct ViewSample {
    std::chrono::steady_clock::time_point start{};
    uint64_t count{};
    void poll() {
        using namespace std::chrono;
        auto now=steady_clock::now();
        double seconds=duration<double>(now-start).count();
        if(seconds<10.) return;
        auto total=precipitationGateStats().frames;
        if(start!=steady_clock::time_point{} && seconds<11. && total>count)
            ll::mod::NativeMod::current()->getLogger().info(
                "World views {} over {:.2f}s, {:.1f}/s",total-count,seconds,(total-count)/seconds);
        start=now;
        count=total;
    }
} viewSample;
struct PendingSplash { SplashCue cue; int ticks; };
std::deque<PendingSplash> sounds;
std::uintptr_t soundDimension{};
WeatherBudget weatherBudget;
WeatherScene weatherScene;
WindDomain field;
SnowTracks tracks;
snow_terrain::SnowModulation snowDensity{0};
ll::event::ListenerPtr snowEdits;
struct SnowChanges {
    std::mutex guard;
    std::vector<std::pair<uintptr_t,SnowKey>> edits;
    bool overflow{};
    void changed(ll::event::BlockChangedEvent const& event) {
        if(event.layer()!=0 || !event.blockSource().getLevel().isClientSide()) return;
        if(!snow_terrain::snowCandidate(event.previousBlock().getTypeName(),true) &&
           !snow_terrain::snowCandidate(event.newBlock().getTypeName(),true)) return;
        invalidateSnowHalo();
        auto const& p=event.pos();
        auto id=reinterpret_cast<uintptr_t>(&event.blockSource().getDimension());
        std::lock_guard lock(guard);
        if(edits.size()<2048) edits.emplace_back(id,SnowKey{p.x,p.y,p.z});
        else overflow=true;
    }
    void apply(uintptr_t id) {
        std::lock_guard lock(guard);
        if(overflow) { tracks={}; clearSnow(); }
        for(auto const& [world,key]:edits) if(world==id) tracks.invalidate(key);
        edits.clear();
        overflow=false;
    }
} snowChanges;
std::vector<FppSnowBlockV1> snowFrame;
Vector vector(Vec3 const& v) { return {v.x, v.y, v.z}; }
Vec3 native(Vector v) { return {float(v.x), float(v.y), float(v.z)}; }
float unit() {
    static thread_local std::minstd_rand random{std::random_device{}()};
    return std::generate_canonical<float, 24>(random);
}

ripple::Emitter relay;
uint64_t markerSequence{},sentMarkers{};
uint64_t blastDrops{},blastGenerated{};
uint64_t droplets{},collisions{},unavailablePaths{};
debris::Client blocksClient;
debris::grab::WithGrab<debris::sound::ClientFeedback> blockAudio;
debris::grab::GrabInput grabInput;
debris::effects::Timeline blockEffects;
uint64_t windApplied{},windSheltered{},windUnavailable{},windLimited{},windWoken{};
struct SplashAudioStats {
    unsigned requests{},muted{},outOfRange{},delayed{},started{},failed{};
};
SplashAudioStats splashAudio;
debris::mining::Observer miningObserver;
debris::mining::Observer::Stats miningTotals{};
uint64_t blastCount{},blastBodies{};
bool blocksActive{},weatherRenderer{};
SprintStats sprintStats;
uint64_t weatherTicks{},weatherMicros{},peakWeatherMicros{};
int weatherPeak{};
struct WeatherPeakSample {uint64_t simulation{};int before{},after{};} slowestWeather;
struct DebrisTotals {uint64_t ticks{},steps{},spawned{},wet{},sleeping{},contacts{},waves{},currents{};};
std::array<DebrisTotals,3> perDimension{};
uint64_t blockEvents{},fragments{},droppedEvents{},blockContacts{},peakObjects{},terrainReads{};
uint64_t localEntries{},localDrops{},hullEntries{},recoveredFalls{},hullDrops{},waveHits{},waveDrops{};
struct OceanWind {
    uintptr_t dimension{};
    std::optional<ripple::WindMarker> marker;
    unsigned ticks{},submitted{},waiting{};
    void update(uint64_t tick,Actor& camera,Vector eye,ExportedOcean& pack) {
        if(!pack.windHeading || !pack.fftSide) return;
        static HashedString const signal(ripple::markerEffect);
        auto const id=reinterpret_cast<uintptr_t>(&camera.getDimension());
        if(id!=dimension) {
            *this={};
            dimension=id;
        }
        // The linked effects pack can finish registering after the first
        // world tick. Retry once per second until the marker is available.
        if(!marker && waiting++%20==0) {
            auto client=ll::service::getClientInstance();
            if(client && client->getMinecraftGame_DEPRECATED().getParticleEffectGroup().getParticleEffectInfo(signal)) {
                auto const& wind=overworldWind();
                marker.emplace(wind.heading(wind.direction(int(std::floor(eye.x)),int(std::floor(eye.y)),tick),tick));
            }
            if(marker || waiting==1)
                ll::mod::NativeMod::current()->getLogger().info("FFT initial heading {} local {}",
                    marker ? marker->degrees() : pack.heading,bool(marker));
        }
        if(!marker) return;
        pack.heading=marker->degrees();
    }
    void send(Level& level,Actor& camera,Vector eye,ExportedOcean const& pack,double seconds,bool enhanced,bool pause=false) {
        if(!marker || !pack.windHeading || !pack.fftSide) return;
        static HashedString const signal(ripple::markerEffect);
        ++ticks;
        if(pause ? (!pack.pauseSignal || (ticks>3 && ticks%5!=0)) : (ticks>30 && ticks%10!=0)) return;
        auto const forward=camera.getViewVector(1.f);
        auto const proxy=ripple::carrier({eye.x,eye.y,eye.z},{forward.x,forward.y,forward.z});
        if(!proxy) return;
        auto& vars=*camera.mMolangVariables;
        auto set=[&](char const* name,float value){
            vars.setMolangVariable(HashedString(name),::MolangScriptArg(value));
        };
        auto submit=[&](ripple::Marker const& packet) {
            set("variable.fpp_ru",packet.u); set("variable.fpp_rv",packet.v);
            set("variable.fpp_rr",packet.r); set("variable.fpp_rg",packet.g);
            set("variable.fpp_rb",packet.b); set("variable.fpp_ra",packet.a);
            level.addParticleEffect(signal,Vec3{float(proxy->x),float(proxy->y),float(proxy->z)},vars);
        };
        if(pause) {
            submit(ripple::pauseMarker());
            ++submitted;
            return;
        }
        submit(marker->packet());
        if(pack.controls) {
            if(auto const signals=ocean_packets::packets(pack.waves))
                for(auto const& packet:*signals) submit(packet);
        }
        if(pack.phaseSignal) {
            if(auto const stamp=ripple::phaseMarker(seconds,enhanced)) submit(*stamp);
        }
        ++submitted;
    }
};
OceanWind oceanWind;

void emitRippleSignals(Level& level,Actor& camera) {
    ++markerSequence;
    auto const& events=weatherScene.ripples();
    if(!settings.oceanPhysics) return;
    bool const layered=settings.pack.relay && settings.pack.ripples && settings.surface.oceanRipples;
    if(layered || settings.oceanParticles || settings.surface.oceanRipples) {
        auto const& state=ocean.waveState();
        std::array<FppRippleV1,32> blasts{};
        size_t count=0;
        sentMarkers+=relay.send(level,camera,events,markerSequence,13.f*state.height_multiplier*state.height_factor,
            [&](FppRippleV1 e){if(count<blasts.size()) blasts[count++]=e;},layered);
        if(settings.oceanParticles && count) {
            auto const spray=blast::emit<2000>(level,camera,std::span<FppRippleV1 const>{blasts.data(),count},
                                                settings.water.oceanParticleAlpha);
            ll::mod::NativeMod::current()->getLogger().debug("Blast spray generated {} sent {} contacts {} skipped {}",
                spray.generated,spray.sent,spray.contacts,spray.skipped);
            blastDrops+=spray.sent;
            blastGenerated+=spray.generated;
        }
        if(settings.surface.oceanRipples)
            for(size_t i=0;i<count;++i) weatherScene.addImpulse(blasts[i]);
    }
    if(layered || !settings.pack.ripples || !settings.surface.oceanRipples || events.empty()) return;
    static HashedString const signal(ripple::markerEffect);
    auto client=ll::service::getClientInstance();
    if(!client || !client->getMinecraftGame_DEPRECATED().getParticleEffectGroup().getParticleEffectInfo(signal))
        return;
    auto& vars=*camera.mMolangVariables;
    auto set=[&](char const* name,float value){
        vars.setMolangVariable(HashedString(name),::MolangScriptArg(value));
    };
    for(uint32_t i=0;i<events.size();++i) {
        auto const& event=events[i];
        auto m=ripple::marker(event,markerSequence,i);
        if(!m) continue;
        set("variable.fpp_ru",m->u); set("variable.fpp_rv",m->v);
        set("variable.fpp_rr",m->r); set("variable.fpp_rg",m->g);
        set("variable.fpp_rb",m->b); set("variable.fpp_ra",m->a);
        level.addParticleEffect(signal,Vec3{float(event.x),float(event.y),float(event.z)},vars);
        ++sentMarkers;
    }
}

void playSplash(SplashCue const& cue) {
    if (auto client=ll::service::getClientInstance()) {
        auto engine=client->getSoundEngine();
        if(engine->play("fabsphysicspro.water.splash",native(cue.position),cue.volume,cue.pitch,std::nullopt)!=0)
            ++splashAudio.started;
        else ++splashAudio.failed;
    }
}

void scheduleSplash(ImpactKind kind,Impact impact,Vector feet,double lift,Vector eye) {
    if (!settings.water.localSplashPack || !impact.count) return;
    ++splashAudio.requests;
    auto cue=splashCue(kind,impact,feet,lift,settings.water.oceanSplashVolumeNew,unit());
    if (!cue) {++splashAudio.muted;return;}
    auto p=cue->position;
    double distance=std::hypot(p.x-eye.x,p.y-eye.y,p.z-eye.z);
    if (!(distance<=16.*std::max(1.f,cue->volume)) || distance>INT32_MAX) {++splashAudio.outOfRange;return;}
    if (distance<=10.) playSplash(*cue);
    else if (sounds.size()<256) {
        sounds.push_back({*cue,int(distance/2.)});
        ++splashAudio.delayed;
    }
}

void advanceSplashAudio(std::uintptr_t key) {
    if (!key || key!=soundDimension) sounds.clear();
    soundDimension=key;
    for (auto i=sounds.begin();i!=sounds.end();) {
        if (--i->ticks>0) { ++i; continue; }
        playSplash(i->cue);
        i=sounds.erase(i);
    }
}

struct BedrockWater {
    BlockSource& blocks;
    int bottom, top;

    Cell block(int x, int y, int z) const {
        if (y < bottom || y >= top) return Cell::Other;
        int const value=physics_pro::ocean::sample(blocks,BlockPos{x,y,z});
        if(value==8) return Cell::StillWater;
        if(value>0) return Cell::Flowing;
        return value==0 ? Cell::Air : Cell::Other;
    }

    int operator()(int x, int y, int z) const {
        if (!blocks.hasChunksAt(BlockPos{x,y,z}, 0, false)) return 0;
        return clearDepth(x, y, z, [&](int bx, int by, int bz) { return block(bx,by,bz); });
    }
};

void finishSnow(Dimension& dimension) {
    auto& blocks=dimension.getBlockSourceFromMainChunkSource();
    int const bottom=blocks.getMinHeight(), top=blocks.getMaxHeight();
    tracks.finish([&](SnowKey const& key)->snow_terrain::SnowSample {
        BlockPos const p{key[0],key[1],key[2]};
        if(key[1]<bottom || key[1]>=top || !blocks.hasChunksAt(p,0,false)) return {};
        return snow_terrain::readSnow(blocks,p,blocks.getBlock(p),settings.appearance.grassSnowy);
    },true);
}

void movementRipples(Actor& actor, bool boat, bool airborne, Vector const* recovered=nullptr) {
    Vector const pos=vector(actor.getFeetPos());
    auto const v=recovered ? *recovered : vector(actor.getPosDelta());
    if(!validPosition(pos) || !rippleMotion(v,airborne,actor.isSpectator())) return;
    auto& blocks=actor.getDimension().getBlockSourceFromMainChunkSource();
    BlockPos const above{int(std::floor(pos.x)),int(std::floor(pos.y))+1,int(std::floor(pos.z))};
    if(above.y<blocks.getMinHeight() || above.y>=blocks.getMaxHeight() || !blocks.hasChunksAt(above,0,false)) return;
    if(!blocks.getBlock(above).isAir() && !(actor.isPlayer() && above.y+1<blocks.getMaxHeight() &&
        blocks.getBlock(BlockPos{above.x,above.y+1,above.z}).isAir())) return;
    auto const& box=actor.getAABB();
    auto const last=vector(actor.getInterpolatedPosition(0.0f));
    auto const here=vector(actor.getPosition());
    Vector const previous{pos.x+last.x-here.x,pos.y+last.y-here.y,pos.z+last.z-here.z};
    weatherScene.movement(pos,previous,v,box.max.x-box.min.x,boat);
}

void clearSceneLocked();
void clearTransientLocked(bool seek=false);
replay::Timeline timeline;
replay::WaveHistory waveHistory;
replay::RainHistory rainHistory;
unsigned replayViewTicks{};

fft::Clock replayWaveClock(Level& level,Dimension& dimension,PlaybackState const& state) {
    auto const& waves=settings.pack.waves;
    auto const* weather=dimension.mWeather.get();
    float const rain=weather?std::clamp(float(weather->mRainLevel),0.f,1.f):0.f;
    float const thunder=weather?std::clamp(float(weather->mLightningLevel),0.f,1.f):0.f;
    return waveHistory.at(reinterpret_cast<uintptr_t>(&level),int(dimension.getDimensionId()),
                          state.currentTick,waves,waves.weather(rain,thunder),replay::editorPaused(state.flags));
}

// A seek can end on a paused tick without a single simulation update.
// Republish with this generation and current lighting. An unseen location
// gets one deterministic initial shower, without advancing the replay.
void pausedWeather(LocalPlayer& viewer,PlaybackState const& state,
                   std::optional<debris::Vec> const& drawn) {
    if(!settings.replaceStockPrecipitation || !weatherRenderer ||
       !settings.surface.nativePrecipitation || !settings.weather.weatherParticles)return;
    auto& dim=viewer.getDimension();
    auto const id=reinterpret_cast<uintptr_t>(&dim);
    auto& level=viewer.getLevel();
    auto const key=reinterpret_cast<uintptr_t>(&level);
    if(!dim.mWeather.get() || !(float(dim.mWeather.get()->mRainLevel)>0.f) ||
       state.currentTick<0 || controls::paused()) {
        updatePrecipitationGate(nullptr,false);
        weather_particles::clear();
        return;
    }
    auto* actor=cameraActor(level);
    if(!actor || &actor->getDimension()!=&dim)actor=&viewer;
    bool const detached=replay::useDrawnView(state);
    auto const eye=drawn && detached ? Vector{drawn->x,drawn->y,drawn->z} : vector(actor->getEyePos());
    auto const old=weather_particles::detail::latest.load();
    if(old && old->level==key && !old->rows.empty() && !old->resource.expired() &&
       old->sample && old->sample->fraction(state,0.f)) {
        // The first rendered camera may arrive one client tick after a seek.
        // Never keep the observer's shower when the editor moves away.
        if((detached && !drawn) || rainHistory.covers(id,old->sample->tick,eye)) {
            updatePrecipitationGate(&dim,true);
            return;
        }
        rainHistory.leave(weatherScene);
        weather_particles::clear();
    }
    updatePrecipitationGate(nullptr,false);
    bool needsModel=false;
    if(!weather_particles::publish(viewer,nullptr,state,needsModel))return;
    if(!rainHistory.restore(weatherScene,id,state.currentTick,eye)) {
        weatherScene.clearParticles();
        weatherScene.begin(id);
        weatherScene.extended(true,settings.performanceLimits.weatherParticles);
        auto tick=replay::weatherTick(state,0);
        weatherScene.beginReplayBirths(replay::weatherSeed(tick));
        updateWeatherEffects(level,*actor,eye,settings,weatherBudget,weatherScene,field,
            replay::weatherSource(state,unit),true,tick,replay::weatherSource<true>(state,unit),true);
    }
    if(!weatherScene.liveCount()){weather_particles::clear();return;}
    if(weather_particles::publish(viewer,&weatherScene,state,needsModel)) {
        rainHistory.mark(id,state.currentTick,eye);
        updatePrecipitationGate(&dim,true);
        publishSurface(weatherScene);
    }
}

void onTick(ll::event::ClientLevelTickEvent& event) {
    std::lock_guard lock(sceneGuard);
    auto const state=replay::current();
    auto const step=timeline.advance(state);
    if(step.clear) {
        controls::reset();
        suspendSnowCameraClip();
        clearTransientLocked(step.seek);
        if(logViews) ll::mod::NativeMod::current()->getLogger().info(
            "Playback transition flags {} generation {} tick {}",state.flags,state.seekGeneration,state.currentTick);
    }
    // Keep one recent camera through pause and perspective changes. Only
    // freecam and exports use it. Timeline clears it on seek or replay exit.
    auto const drawnCamera=step.replay
        ? debris::renderedView(reinterpret_cast<uintptr_t>(&event.level()))
        : std::optional<debris::Vec>{};
    if(step.hold) {
        // A paused replay can go straight into an export. Look while the
        // editor still draws the viewer.
        if(auto client=ll::service::getClientInstance())
            if(auto* viewer=client->getLocalPlayer();viewer && &viewer->getLevel()==&event.level()) {
                debris::keepDefinition(*viewer);
                if(replay::editorPaused(state.flags) && !(state.flags&PLAYBACK_STATE_CATCHING_UP))
                    pausedWeather(*viewer,state,drawnCamera);
                // Seek clears the last ocean sample. A paused editor may
                // render for minutes before the next simulation tick.
                if(settings.oceanPhysics && settings.pack.replayClock &&
                   !(state.flags&PLAYBACK_STATE_CATCHING_UP)) {
                    auto const key=reinterpret_cast<uintptr_t>(&event.level());
                    auto const saved=replay::water::latest.load();
                    if(!saved || saved->level!=key || saved->resource.expired() ||
                       saved->sample.tick!=state.currentTick || saved->sample.generation!=state.seekGeneration) {
                        auto const phase=replayWaveClock(event.level(),viewer->getDimension(),state);
                        replay::water::publish(key,{state.seekGeneration,state.currentTick,phase.seconds,
                            .05*phase.speed*double(.77f)*settings.pack.waves.speed,settings.enhancedSeafoam});
                    }
                }
            }
        return;
    }
    bool const wasPaused=controls::paused();
    bool const gameplay=!step.replay && controls::poll(event.level());
    controls::Tick timings;
    bool const paused=controls::paused();
    if(paused!=wasPaused) {
        if(paused) clearSceneLocked();
        ll::mod::NativeMod::current()->getLogger().info("Client physics enabled {}",!paused);
    }
    if(logViews) viewSample.poll();
    menu::Changes changes;
    if(menu::take(changes)) {
        auto before=settings.fabric;
        changes.apply(settings);
        auto const& now=settings.fabric;
        if(before.leashPhysics!=now.leashPhysics || before.leashLength!=now.leashLength) {
            leads::reset();
            leads::setup(now.leashPhysics,now.leashLength);
        }
        fishing::tune(now.fishingLineLength);
        banners::tune(now.bannerPhysicsRange,now.clothSmoothShading);
        liquid::setVolume(settings.liquidSettings.liquidComputeSoundVolume);
        if(blocksActive && settings.blocks)settings.blocks->apply(blocksClient.world.config);
        ll::mod::NativeMod::current()->getLogger().info(
            "Applied {} live settings. Fishing line {} blocks, smooth cloth {}, snow track range {}",
            changes.dirty.count(),now.fishingLineLength,now.clothSmoothShading,settings.snow.snowTrackDistance);
    }
    auto& level = event.level();
    auto const windTick=replay::weatherTick(state,level.getCurrentTick().tickID);
    if(paused!=wasPaused && settings.renderSnow && settings.snow.snowPhysics) {
        // Snow surfaces are baked into chunk meshes. Queue a non-immediate
        // refresh only on a toggle, never on each tick of the suspended state.
        auto client=ll::service::getClientInstance();
        auto* renderer=client?client->getLevelRenderer():nullptr;
        if(auto* eye=cameraActor(level); renderer && eye) {
            if(!paused) updateSnowRenderer(&eye->getDimension(),vector(eye->getEyePos()));
            if(auto coordinator=renderer->getRenderChunkCoordinator(eye->getDimension().getDimensionId()))
                coordinator->_setAllDirty(false,false);
        }
    }
    if(paused) {
        if(settings.pack.pauseSignal) {
            if(auto* eye=cameraActor(level)) {
                auto pack=settings.pack;
                auto pos=vector(eye->getEyePos());
                oceanWind.update(windTick,*eye,pos,pack);
                oceanWind.send(level,*eye,pos,pack,0.,false,true);
            }
        }
        return;
    }
    if(wasPaused) {
        ll::mod::NativeMod::current()->getLogger().info("FFT suspension signals {}",oceanWind.submitted);
        oceanWind={};
    }
    if(settings.oceanPhysics) {
        auto change=refreshOceanTerrain(settings.pack);
        if(change.reset) {
            // Reset only the water channels. Restart the control burst even
            // when two different shaders use identical FFT parameters.
            ocean={};
            oceanWind={};
            contacts={};
            relay.reset();
            clearWaterCamera();
            clearPoses();
            enableBoatRender(settings.pack.tickClock ? BoatRenderMode::Tilt : BoatRenderMode::Observe);
            pendingWaterMesh|=change.remesh;
        }
    }
    bool const custom = hasCustomBoats();
    bool const particlesEnabled = settings.oceanParticles && settings.oceanPhysics;
    bool const snowEnabled=settings.snow.snowPhysics && settings.snow.snowTracks;
    auto* camera = cameraActor(level);
    if(step.localCamera() && camera && settings.pack.tickClock && !pickAttempted) {
        pickAttempted=true;
        if(!enableWaterPick(level,settings.oceanAdjustHitbox))
            ll::mod::NativeMod::current()->getLogger().warn("Ocean targeting unavailable for this client");
    }
    if(settings.pack.tickClock) updateBoatMasks();
    if(step.localCamera() && camera && settings.renderSnow && settings.snow.snowPhysics)
        startSnowCameraClip(level,{settings.snow.snowQuality,settings.appearance.snowType==0,
            settings.appearance.snowSmoothShading,settings.appearance.grassSnowy,
            settings.appearance.snowThickness,settings.appearance.snowLOD2},true,&snowDensity);
    auto* dimensionHere=camera ? &camera->getDimension() : nullptr;

    item_effects::tick(dimensionHere,reinterpret_cast<uintptr_t>(&level));
    ragdoll::native::tick(dimensionHere,reinterpret_cast<uintptr_t>(&level));
    advanceSplashAudio(reinterpret_cast<std::uintptr_t>(dimensionHere));
    if(weatherScene.begin(reinterpret_cast<uintptr_t>(dimensionHere))) weatherBudget={};
    Vector const eye = camera ? vector(camera->getEyePos()) : Vector{};
    std::optional<debris::Vec> replayEye;
    if(step.replay) {
        if(auto client=ll::service::getClientInstance()) {
            auto const& p=client->getCamera().mPosition.get();
            std::optional<replay::ViewPoint> drawn;
            if(drawnCamera) drawn=replay::ViewPoint{drawnCamera->x,drawnCamera->y,drawnCamera->z};
            if(auto view=replay::effectView(state,{p.x,p.y,p.z},drawn))
                replayEye=debris::Vec{view->x,view->y,view->z};
            if(logViews && replay::useDrawnView(state) && replayViewTicks++%50==0) {
                auto* owner=client->getLocalPlayer();
                auto const own=owner?owner->getEyePos() : ::Vec3{};
                ll::mod::NativeMod::current()->getLogger().info(
                    "Replay view tick {} mode {} flags {} sampled {} client gap {} player gap {} breaks {} fragments {} actor gap {} weather {}",
                    state.currentTick,state.cameraMode,state.flags,drawn.has_value(),
                    drawn?replay::distance(*drawn,{p.x,p.y,p.z}):-1.,
                    drawn && owner?replay::distance(*drawn,{own.x,own.y,own.z}):-1.,blockEvents,fragments,
                    drawn && camera?replay::distance(*drawn,{eye.x,eye.y,eye.z}):-1.,weatherScene.liveCount());
            }
        }
    }
    // Use the same visible area for rain, snow and water as for debris.
    // Keep actor positions for interaction and motion calculations.
    Vector const viewEye=replayEye ? Vector{replayEye->x,replayEye->y,replayEye->z} : eye;
    updateOceanSubdivision(dimensionHere,viewEye,
        settings.pack.tickClock && settings.oceanPhysics && settings.oceanTessellation,
        settings.oceanTessellationDistance);
    if(pendingWaterMesh && dimensionHere) {
        // Terrain stores the depth channel in baked vertex colours. Request
        // one non-immediate refresh only when that representation changes.
        auto client=ll::service::getClientInstance();
        auto* renderer=client?client->getLevelRenderer():nullptr;
        if(renderer) {
            if(auto coordinator=renderer->getRenderChunkCoordinator(dimensionHere->getDimensionId())) {
                coordinator->_setAllDirty(false,false);
                pendingWaterMesh=false;
            }
        }
    }
    auto* snowDimension = snowEnabled && camera ? &camera->getDimension() : nullptr;
    if(snowEnabled) snowChanges.apply(reinterpret_cast<uintptr_t>(snowDimension));
    bool const sampleSnow=snowEnabled && tracks.begin(reinterpret_cast<uintptr_t>(snowDimension),viewEye,settings.snow);
    if (snowEnabled && !sampleSnow && tracks.collect(snowFrame)) publishSnow(snowFrame);
    timings.begin();
    bool weatherReady=false, needsWeatherModel=false;
    if (camera && (settings.weather.weatherParticles || settings.weather.windPhysics || settings.windVolume>0.f)) {
        auto client=ll::service::getClientInstance();
        auto* local=client && weatherRenderer ? client->getLocalPlayer() : nullptr;
        bool const batch=local && (weatherScene.liveCount() || (dimensionHere && dimensionHere->mWeather.get() &&
            float(dimensionHere->mWeather.get()->mRainLevel)>0.f)) && &local->getLevel()==&level && &local->getDimension()==dimensionHere &&
            (weather_particles::levelKey()==reinterpret_cast<uintptr_t>(&level) ||
             weather_particles::publish(*local,nullptr,state,needsWeatherModel));
        weatherScene.extended(batch,settings.performanceLimits.weatherParticles);
        int const beforeWeather=weatherScene.liveCount();
        auto start=std::chrono::steady_clock::now();
        if(step.replay) weatherScene.beginReplayBirths(replay::weatherSeed(windTick));
        updateWeatherEffects(level,*camera,viewEye,settings,weatherBudget,weatherScene,field,
                             replay::weatherSource(state,unit),batch,windTick,replay::weatherSource<true>(state,unit));
        weatherReady=weatherScene.liveCount()>0;
        if(batch && weatherReady) {
            auto const simulated=std::chrono::steady_clock::now();
            weatherReady=weather_particles::publish(*local,&weatherScene,state,needsWeatherModel);
            if(step.replay && weatherReady && !(state.flags&PLAYBACK_STATE_EXPORTING))
                rainHistory.mark(reinterpret_cast<uintptr_t>(dimensionHere),state.currentTick,viewEye);
            auto const micros=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now()-start).count());
            weatherMicros+=micros;
            if(micros>peakWeatherMicros) {
                peakWeatherMicros=micros;
                slowestWeather={uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                    simulated-start).count()),beforeWeather,weatherScene.liveCount()};
            }
            weatherPeak=std::max(weatherPeak,weatherScene.liveCount());
            ++weatherTicks;
        } else if(weather_particles::levelKey()) weather_particles::clear();
    } else {
        weather_particles::clear();
        stopWindAudio();
        field.begin(0,0);
        clearWind();
    }
    if (settings.replaceStockPrecipitation)
        updatePrecipitationGate(dimensionHere, settings.surface.nativePrecipitation &&
            settings.weather.weatherParticles && weatherReady);
    timings.end(controls::Weather);
    timings.begin();
    std::vector<debris::WaterEntry> blockSpray;
    LocalPlayer* renderOwner=nullptr;
    if(blocksActive) {
        if(auto key=controls::takeGrab();key>=0) {
            if(!grabInput.disable(blockAudio.joint) || !grabInput.enable(key))
                ll::mod::NativeMod::current()->getLogger().warn("Debris grab rebind unavailable. Restart to retry.");
            else ll::mod::NativeMod::current()->getLogger().info("Debris grab binding updated, enabled {}",key!=0);
        }
        auto client=ll::service::getClientInstance();
        auto* local=client ? client->getLocalPlayer() : nullptr;
        if(local && &local->getLevel()==&level) {
            auto const& listener=client->getCamera().mPosition.get();
            debris::Vec from{listener.x,listener.y,listener.z};
            auto const playerEye=local->getEyePos();
            debris::Vec const fallback{playerEye.x,playerEye.y,playerEye.z};
            if(replayEye) from=*replayEye;
            else if(!from.valid() || (from-fallback).sq()>64.) from=fallback;
            blockAudio.beginAt(from,reinterpret_cast<std::uintptr_t>(dimensionHere),settings.blocks->soundVolume);
            auto& world=blocksClient.world;
            world.applyLimits(settings.performanceLimits,replayEye.value_or(fallback),blockAudio.joint.id());
            if(gameplay && world.config.maxObjects) grabInput.sample(*local,blockAudio.joint,world.bodies());
            else grabInput.reset(blockAudio.joint);
            debris::wind::Tick blockStep(*local,dimensionHere,settings.weather,field,blockAudio);
            blockEffects.begin(from,reinterpret_cast<std::uintptr_t>(dimensionHere));
            debris::effects::Listener expiry(blockEffects,*settings.blocks,blockStep);
            auto stats=blocksClient.tick(*local,*settings.blocks,[&](debris::Impact hit) {
                if(!settings.oceanPhysics || !dimensionHere || &local->getDimension()!=dimensionHere) return;
                auto e=debris::waterEntry(hit,blocksClient.world.bodies(),settings.surface.oceanRipples,particlesEnabled);
                if(e.ripple) weatherScene.addImpulse(*e.ripple);
                if(e.splash.count) scheduleSplash(ImpactKind::Entry,e.splash,e.position,0.,eye);
                if(e.spray) blockSpray.push_back(e);
            },&expiry,settings.oceanPhysics && settings.pack.tickClock,replayEye);
            debris::effects::ClientSink effectSink{local->getLevel()};
            blockEffects.flush(effectSink);
            auto const id=unsigned(int(local->getDimensionId()));
            if(id<perDimension.size() && (stats.live || stats.spawn.spawned || stats.motion.retired)) {
                auto& total=perDimension[id];
                ++total.ticks;total.steps+=stats.motion.steps;total.spawned+=stats.spawn.spawned;
                total.wet+=stats.motion.wet;total.sleeping+=stats.motion.sleeping;
                total.contacts+=stats.motion.contacts;total.waves+=stats.waves;total.currents+=stats.currents;
            }
            windApplied+=blockStep.stats.applied;
            windSheltered+=blockStep.stats.sheltered;
            windUnavailable+=blockStep.stats.unavailable;
            windLimited+=blockStep.stats.limited;
            windWoken+=blockStep.stats.woken;
            blockEvents+=stats.observed;
            droppedEvents+=stats.dropped;
            fragments+=stats.spawn.spawned;
            peakObjects=std::max(peakObjects,uint64_t(stats.live));
            blockContacts+=stats.motion.contacts;
            terrainReads+=stats.reads;
            auto const terrainEye=replayEye.value_or(fallback);
            debris::mining::probe::observe(level,local->getDimension(),settings.blocks,
                world.config.enabled && world.config.maxObjects,world,terrainEye.x,terrainEye.y,terrainEye.z);
            auto m=miningObserver.tick(*local,*settings.blocks,&blocksClient.world);
            miningTotals.blasts+=m.blasts;
            miningTotals.queued+=m.queued;
            blastCount+=stats.motion.explosions;
            blastBodies+=stats.motion.blastBodies;
            miningTotals.oriented+=m.oriented;
            miningTotals.generic+=m.generic;
            miningTotals.destroy+=m.destroy;
            miningTotals.dropped+=m.dropped;
            miningTotals.valid+=m.valid;
            miningTotals.admitted+=m.admitted;
            for(size_t i=0;i<m.faces.size();++i) miningTotals.faces[i]+=m.faces[i];
            renderOwner=local;
        } else {
            blockAudio.reset();
            blockEffects.reset();
            grabInput.reset(blockAudio.joint);
            debris::clearRender();
        }
    }
    timings.end(controls::Debris);
    auto publishBlocks=[&]{
        if(renderOwner) debris::publishRender(*renderOwner,blocksClient.world.bodies(),settings.blocks.get(),
                                             settings.pack.tickClock && settings.pack.triangles,replayEye);
    };
    timings.begin();
    liquid::update(level,weatherScene,settings.oceanPhysics && settings.surface.oceanRipples,
                   settings.pack.tickClock && settings.pack.liquid,settings.blocks.get(),settings.performanceLimits.cpuThreads);
    timings.end(controls::Liquid);
    if(timings.active) {
        timings.sample.bodies=blocksClient.world.bodies().size();
        timings.sample.weather=weatherScene.liveCount();
        timings.sample.grabbing=blockAudio.joint.id()!=0;
    }
    bool const scan=settings.oceanPhysics || settings.debris.sprintingPhysicsParticles || sampleSnow;
    bool const plants=vegetation::active();
    auto actors=(scan || plants || needsWeatherModel || smoke::active() || leads::active() || fishing::active() || throwable::active())?level.getRuntimeActorList():std::vector<Actor*>{};
    bool plantTick=false,smokeTick=false;
    if(auto game=ll::service::getClientInstance()) {
        if(auto* owner=game->getLocalPlayer();owner && &owner->getLevel()==&level) {
            // Reuse this tick's actor scan. Keep only a weak definition for
            // the next weather tick, cleared on world changes like debris.
            if(needsWeatherModel && &owner->getDimension()==dimensionHere)
                debris::particles::definition(*owner,actors);
            if(leads::active())leads::tick(*owner,dimensionHere,settings.weather,field,actors);
            if(smoke::active()) {
                timings.begin();
                auto* smokeDim=replayEye && !dimensionHere ? &owner->getDimension() : dimensionHere;
                smoke::tick(*owner,smokeDim,settings.weather,field,actors,blocksClient.world.fireTargets(),replayEye);
                timings.end(controls::Smoke);
                smokeTick=true;
            }
            if(plants) {vegetation::tick(*owner,dimensionHere,settings.weather,field,actors);plantTick=true;}
            if(fishing::active())fishing::tick(*owner,dimensionHere,settings.weather,field,actors);
        }
    }
    if(plants && !plantTick) vegetation::reset();
    if(smoke::active() && !smokeTick) smoke::reset();
    banners::tick(level,dimensionHere,settings.weather,field,settings.performanceLimits.activeBanners,settings.performanceLimits.clothThreads);
    wearables::tick(level,dimensionHere,settings.weather,field,settings.fabric.clothSmoothShading,settings.performanceLimits.clothThreads);
    throwable::tick(level,dimensionHere,actors);
    if (!scan) {
        publishBlocks();
        if (settings.renderSnow) updateSnowRenderer(dimensionHere,viewEye);
        if(camera) publishSurface(weatherScene); else clearSurface();
        return;
    }
    static HashedString const spray("fabsphysicspro:ocean_splash");
    static HashedString const sprites[]={
        HashedString("fabsphysicspro:ocean_splash_0"),HashedString("fabsphysicspro:ocean_splash_1"),
        HashedString("fabsphysicspro:ocean_splash_2"),HashedString("fabsphysicspro:ocean_splash_3")
    };
    static HashedString const contactSprites[]={
        HashedString("fabsphysicspro:ocean_splash_0_contact"),HashedString("fabsphysicspro:ocean_splash_1_contact"),
        HashedString("fabsphysicspro:ocean_splash_2_contact"),HashedString("fabsphysicspro:ocean_splash_3_contact"),
        HashedString("fabsphysicspro:ocean_splash_contact")
    };
    std::optional<spray::BlockQuery> query;
    std::optional<spray::Batch> batch;
    bool textured=false;
    std::optional<bool> packAvailable;
    auto emit = [&](Splash const& splash) {
        if (settings.water.oceanParticleAlpha<=0.f) return;
        if (!packAvailable.has_value()) {
            auto client=ll::service::getClientInstance();
            packAvailable=camera && client && client->getMinecraftGame_DEPRECATED()
                .getParticleEffectGroup().getParticleEffectInfo(spray)!=nullptr;
            if (*packAvailable) {
                auto& group=client->getMinecraftGame_DEPRECATED().getParticleEffectGroup();
                textured=std::all_of(std::begin(sprites),std::end(sprites),
                    [&](auto const& name){return group.getParticleEffectInfo(name)!=nullptr;});
                bool const supports=textured ?
                    std::all_of(contactSprites,contactSprites+4,
                        [&](auto const& name){return group.getParticleEffectInfo(name)!=nullptr;}) :
                    group.getParticleEffectInfo(contactSprites[4])!=nullptr;
                if (supports && dimensionHere) {
                    query.emplace(dimensionHere->getBlockSourceFromMainChunkSource());
                    batch.emplace();
                }
            }
        }
        if (!*packAvailable) {
            level.addParticle(ParticleType::WaterSplash,native(splash.position),
                              native(splash.velocity),0,nullptr,false);
            return;
        }
        static thread_local std::minstd_rand visual{std::random_device{}()};
        auto style=splashStyle(splash.kind,settings.water.oceanParticleAlpha,
            [](){return std::generate_canonical<float,24>(visual);},
            [](int n){return std::uniform_int_distribution<int>(0,n-1)(visual);});
        // A client level can route the legacy particle through its effect
        // system and return nullptr. Select one path before spawning anything.
        auto& vars=*camera->mMolangVariables;
        auto set=[&](char const* name,float value){
            vars.setMolangVariable(HashedString(name),::MolangScriptArg(value));
        };
        constexpr float degrees=180.f/std::numbers::pi_v<float>;
        set("variable.fpp_size",style.size);
        set("variable.fpp_life",.05f*style.lifetime);
        set("variable.fpp_alpha",style.baseAlpha);
        set("variable.fpp_gravity",style.gravity);
        set("variable.fpp_roll",style.roll*degrees);
        set("variable.fpp_spin",style.spin*degrees);
        set("variable.fpp_vx",float(splash.velocity.x));
        set("variable.fpp_vy",float(splash.velocity.y));
        set("variable.fpp_vz",float(splash.velocity.z));
        auto const slot=textured ? std::uniform_int_distribution<int>(0,3)(visual) : 4;
        auto const* effect=textured ? &sprites[slot] : &spray;
        if (batch && query) {
            auto const path=batch->forecast(splash,style,*query);
            if (!path) ++unavailablePaths;
            if (path && path->changed) {
                ++collisions;
                spray::bind(*path,style,set);
                effect=&contactSprites[slot];
            }
        }
        ++droplets;
        level.addParticleEffect(*effect,native(splash.position),vars);
    };
    for(auto const& e:blockSpray) emitImpact(e.position,e.splash,.25,{},unit,emit);
    contacts.begin(reinterpret_cast<std::uintptr_t>(&level));
    // Advance the visible dimension once per level tick, even between boats.
    auto* active = settings.oceanPhysics ? dimensionHere : nullptr;
    if (active) {
        auto const* weather = active->mWeather.get();
        float const rain = weather ? float(weather->mRainLevel) : 0.f;
        float const thunder = weather ? float(weather->mLightningLevel) : 0.f;
        auto pack=settings.pack;
        oceanWind.update(windTick,*camera,viewEye,pack);
        bool const replayClock=step.replay && pack.replayClock;
        auto const phase=replayClock?replayWaveClock(level,*active,state):fft::Clock{};
        ocean.begin(reinterpret_cast<std::uintptr_t>(active), fABsPhysicsPro_GetWaveApi(1),
                    rain, thunder, pack, replayClock?replay::oceanSeed(windTick):level.getTime(), windTick,
                    replayClock?&phase:nullptr);
        if(replayClock) {
            if(auto client=ll::service::getClientInstance())
                if(auto* viewer=client->getLocalPlayer();viewer && &viewer->getLevel()==&level)
                    debris::keepDefinition(*viewer);
            replay::water::publish(reinterpret_cast<uintptr_t>(&level),{state.seekGeneration,state.currentTick,
                ocean.simulationTime(),ocean.phasePerTick(),settings.enhancedSeafoam});
            pack.phaseSignal=false; // the draw supplies this stamp
        } else if(replay::water::active.load()) replay::water::clear();
        oceanWind.send(level,*camera,viewEye,pack,ocean.simulationTime(),settings.enhancedSeafoam);
        if (!settings.pack.tickClock) ocean.anchorAt(viewEye.x,viewEye.z);
        else updateWaterCamera(*active,viewEye.x,viewEye.y,viewEye.z,pack,ocean.waveState(),ocean.spectrum());
    }
    bool const heave=active && settings.pack.tickClock;
    beginWaterActors(heave?active:nullptr,settings.oceanStickyEntities);
    if(heave && camera) {
        observeWaterActor(*camera);
        if(auto* mount=camera->getVehicle()) observeWaterActor(*mount);
    }
    for (auto* actor : actors) {
        if (!actor || !actor->isAlive()) continue;
        if(heave && actor!=camera && &actor->getDimension()==active) observeWaterActor(*actor);
        if (sampleSnow && (actor->hasCategory(ActorCategory::Mob) || actor->isPlayer()) &&
            &actor->getDimension()==snowDimension && !(actor->isPlayer() && actor->isSpectator())) {
            auto const& box=actor->getAABB();
            tracks.consider({vector(box.min),vector(box.max),actor->getInterpolatedBodyYaw(1.0f),actor->isPlayer()},vector(actor->getFeetPos()));
        }
        if (!settings.oceanPhysics && !settings.debris.sprintingPhysicsParticles) continue;
        bool const wet = actor->isInWater();
        if (settings.debris.sprintingPhysicsParticles && !wet && camera && actor->isSprinting()
            && &actor->getDimension() == &camera->getDimension())
            sprintDebris(level,*actor,eye,settings.debris,unit,renderOwner?&blocksClient.world:nullptr,sprintStats);
        if (!settings.oceanPhysics) continue;
        bool const ripples=settings.surface.oceanRipples && dimensionHere && &actor->getDimension()==dimensionHere;
        auto const type = actor->getEntityTypeId();
        bool const stock = type==ActorType::BoatRideable || type==ActorType::ChestBoatRideable;
        double const nativeY=actor->getPosDelta().y;
        double entryY=nativeY;
        if ((particlesEnabled || ripples || settings.water.localSplashPack) &&
            &actor->getDimension()==dimensionHere &&
            contacts.observe(actor->getRuntimeID().rawID, wet, actor->isUnderLiquid(SharedTypes::v1_26_20::MaterialType::Water),
                             stock ? actor->getPosition().y : 0.,stock ? &entryY : nullptr)) {
            auto feet=vector(actor->getFeetPos());
            double const lift=entityLift(*actor,1.f);
            auto impact=waterImpact(entryY,lift);
            if(stock) {
                ++hullEntries;
                recoveredFalls+=entryY!=nativeY;
                hullDrops+=particlesEnabled?impact.count:0;
            }
            if(actor==camera) {
                ++localEntries;
                localDrops+=particlesEnabled?impact.count:0;
            }
            scheduleSplash(ImpactKind::Entry,impact,feet,lift,eye);
            if(particlesEnabled) emitImpact(feet,impact,.25,{},unit,emit);
            if(ripples) {
                auto const& box=actor->getAABB();
                weatherScene.entry(feet,entryY,box.max.x-box.min.x);
            }
        }
        if (!wet) continue;
        if (!stock
            && !(custom && customBoat(actor->getTypeName()))) {
            if (ripples) movementRipples(*actor,false,false);
            continue;
        }
        if (actor->isImmersedInWater()) continue;
        auto const rotation = actor->getRotation();
        if (!std::isfinite(rotation.x) || !std::isfinite(rotation.y)) continue;
        float const heading=stock ? stockBoatHeading(rotation.y) : rotation.y;
        double const yaw = heading * std::numbers::pi / 180.;
        double const pitch = rotation.x * std::numbers::pi / 180.;
        Vector const forward{-std::sin(yaw)*std::cos(pitch), -std::sin(pitch), std::cos(yaw)*std::cos(pitch)};
        // Unsupported or unloaded water columns retain the base wake.
        WakeInput input{vector(actor->getPosition()), vector(actor->getInterpolatedPosition(0.0f)),
                        vector(actor->getPosDelta()), forward, heading, 0., true, false};
        recoverRemoteMotion(input);
        auto& dimension = actor->getDimension();
        if (active == &dimension && std::isfinite(input.position.x) && std::isfinite(input.position.y)
            && std::isfinite(input.position.z) && std::abs(input.position.x) < INT32_MAX/2
            && std::abs(input.position.z) < INT32_MAX/2 && std::abs(input.position.y) < INT32_MAX/2) {
            auto& blocks = dimension.getBlockSourceFromMainChunkSource();
            BedrockWater read{blocks, blocks.getMinHeight(), blocks.getMaxHeight()};
            int const x = int(std::floor(input.position.x)), z = int(std::floor(input.position.z));
            int y = int(std::floor(input.position.y));
            if (blocks.hasChunksAt(BlockPos{x,y,z}, 0, false)) {
                if (read.block(x,y,z) != Cell::StillWater) --y;
                if (read.block(x,y,z) == Cell::StillWater && read.block(x,y+1,z) == Cell::Air) {
                    double lift{};
                    auto impact = ocean.update(actor->getRuntimeID().rawID, input, y, read,
                                               &lift,settings.oceanStickyEntities);
                    if(impact.count) {
                        ++waveHits;
                        waveDrops+=particlesEnabled?impact.count:0;
                    }
                    scheduleSplash(ImpactKind::BoatLanding,impact,input.position,lift,eye);
                    if (particlesEnabled)
                        emitImpact(input.position, impact, 1., {input.velocity.x*0.4,0.,input.velocity.z*0.4}, unit, emit);
                }
            }
        }
        if (ripples) movementRipples(*actor,true,input.inPhysicsAir,&input.velocity);
        if (particlesEnabled) emitWake(input, unit, emit);
    }
    publishBlocks();
    if (sampleSnow) {
        finishSnow(*snowDimension);
        if (tracks.collect(snowFrame)) publishSnow(snowFrame);
    }
    if (settings.renderSnow) updateSnowRenderer(dimensionHere,viewEye);
    if(camera) {
        emitRippleSignals(level,*camera);
        publishSurface(weatherScene);
    } else clearSurface();
    contacts.finish();
    finishWaterActors();
    if (active) ocean.finish();
    else { ocean = {}; oceanWind={}; replay::water::clear(); clearPoses(); clearWaterCamera(); }
}

void clearSceneLocked() {
    if (settings.replaceStockPrecipitation) {
        updatePrecipitationGate(nullptr,false);
        auto const stats = precipitationGateStats();
        ll::mod::NativeMod::current()->getLogger().info(
            "Precipitation totals - {} views, {} replaced, {} ticks missing effects, {} stock splashes removed",
            stats.frames,stats.replaced,stats.missingPack,stats.suppressed);
    }
    if (settings.renderSnow) {
        auto const metrics=snowCameraClipStats();
        ll::mod::NativeMod::current()->getLogger().info(
            "Snow camera ticks {} entities {} apis {} global {} installed {} failed {} calls {} owned {} other {} perspective {} third {} local {} eligible {} blocked {} complete {} hits {} shorter {} adjusted {} errors {} vanilla {} distance {}",
            metrics.ticks,metrics.cameraEntities,metrics.entityApis,metrics.globalApis,metrics.installed,metrics.failed,
            metrics.calls,metrics.owned,metrics.otherThread,metrics.perspective,metrics.thirdPerson,metrics.localTarget,
            metrics.eligible,metrics.blocked,metrics.complete,metrics.hits,metrics.shorter,metrics.adjusted,metrics.errors,
            metrics.vanillaDistance,metrics.snowDistance);
        stopSnowCameraClip();
        updateSnowRenderer(nullptr,{});
        auto const s = snowRendererStats();
        ll::mod::NativeMod::current()->getLogger().info(
            "Snow neighbor samples {} unique reads {}",s.haloLookups,s.haloMisses);
        ll::mod::NativeMod::current()->getLogger().info(
            "Snow detail blocks {} {} {} {}, reduced {} {} {}, sections closer {} farther {}",
            s.samples[0],s.samples[1],s.samples[2],s.samples[3],s.reduced[1],s.reduced[2],s.reduced[3],s.closer,s.farther);
        ll::mod::NativeMod::current()->getLogger().info(
            "Snow mesh - {} seen, {} replaced, skipped layout {} shape {} data {}, {} regions, mode {} vertices {} count {} indices {} metadata {}",
            s.seen,s.replaced,s.layoutSkipped,s.shapeSkipped,s.dataSkipped,s.regions,
            s.mode,s.positions,s.count,s.indices,s.metadata);
    }
    updateOceanSubdivision(nullptr,{},false);
    if(settings.pack.tickClock) {
        auto const hull=boatRenderStats();
        if(hull.boats || hull.chestBoats) ll::mod::NativeMod::current()->getLogger().info(
            "Hull draws {} chest {} tilted {} mask calls {} transformed {} pending {}",
            hull.boats,hull.chestBoats,hull.tilted,hull.maskDraws,hull.maskShifts,hull.pending);
    }
    if(settings.oceanTessellation && settings.pack.tickClock) {
        auto const q=oceanSubdivisionStats();
        ll::mod::NativeMod::current()->getLogger().info(
            "Ocean mesh eligible {} replaced {} added {} skipped {} dirty {}",
            q.eligible,q.replaced,q.added,q.skipped,q.dirty);
    }
    if(droplets) ll::mod::NativeMod::current()->getLogger().info(
        "Custom droplets {} collisions {} unavailable paths {}",droplets,collisions,unavailablePaths);
    droplets=collisions=unavailablePaths=0;
    if(localEntries) ll::mod::NativeMod::current()->getLogger().info(
        "Camera water transitions {} requested splash drops {}",localEntries,localDrops);
    localEntries=localDrops=0;
    if(hullEntries || waveHits) ll::mod::NativeMod::current()->getLogger().info(
        "Hull transitions {} recovered falls {} entry drops {} wave impacts {} wave drops {}",
        hullEntries,recoveredFalls,hullDrops,waveHits,waveDrops);
    hullEntries=recoveredFalls=hullDrops=waveHits=waveDrops=0;
    if(settings.pack.fftSide) ll::mod::NativeMod::current()->getLogger().info(
        "FFT contacts side {} active {} serial {}",settings.pack.fftSide,ocean.spectrum().active,ocean.spectrum().serial);
    if(oceanWind.submitted) ll::mod::NativeMod::current()->getLogger().info(
        "FFT heading signals {}",oceanWind.submitted);
    if(replay::water::sent || replay::water::missed) ll::mod::NativeMod::current()->getLogger().info(
        "Replay ocean signals {} with alpha {} missed {}",replay::water::sent.exchange(0),
        replay::water::alphaFrames.exchange(0),replay::water::missed.exchange(0));
    if(sentMarkers) ll::mod::NativeMod::current()->getLogger().info("Ripple signals issued {}",sentMarkers);
    if(blastGenerated) ll::mod::NativeMod::current()->getLogger().info(
        "Explosion droplets {} generated {} sent",blastGenerated,blastDrops);
    blastGenerated=blastDrops=0;
    if(markerSequence) {
        auto const r=relay.stats();
        ll::mod::NativeMod::current()->getLogger().info(
            "Ripple relay notifications {} wet {} packets {} unmatched {} over budget {} missing {}",
            r.notifications,r.wet,r.packets,r.badLayer,r.overBudget,r.missing);
    }
    if(sprintStats.spawned || sprintStats.airborne || sprintStats.full || sprintStats.fallback)
        ll::mod::NativeMod::current()->getLogger().info("Sprint debris {} airborne skipped {} full {} fallback {}",
            sprintStats.spawned,sprintStats.airborne,sprintStats.full,sprintStats.fallback);
    sprintStats={};
    if(blocksActive || blockEvents) {
        auto stats=debris::renderStats();
        auto& log=ll::mod::NativeMod::current()->getLogger();
        log.info("Debris blasts {} queued {} processed {} bodies {}",miningTotals.blasts,miningTotals.queued,blastCount,blastBodies);
        log.info("Mining oriented {} generic {} destroy {} dropped {} valid {} admitted {} faces {} {} {} {} {} {}",
            miningTotals.oriented,miningTotals.generic,miningTotals.destroy,miningTotals.dropped,
            miningTotals.valid,miningTotals.admitted,miningTotals.faces[0],miningTotals.faces[1],miningTotals.faces[2],
            miningTotals.faces[3],miningTotals.faces[4],miningTotals.faces[5]);
        for(size_t i=0;i<perDimension.size();++i) {
            auto const& d=perDimension[i];
            if(d.ticks) log.info("Debris dimension {} ticks {} steps {} spawned {} wet {} asleep {} contacts {} waves {} currents {}",
                i,d.ticks,d.steps,d.spawned,d.wet,d.sleeping,d.contacts,d.waves,d.currents);
        }
        perDimension={};
        log.info("Block changes {} dropped {} fragments {} peak {} contacts {} reads {}",
            blockEvents,droppedEvents,fragments,peakObjects,blockContacts,terrainReads);
        log.info("Block render details {}",debris::renderDiagnostics());
        log.info("Block render calls {} passes {} published {} missing {} overflow {} skipped {} unavailable {} rejected {} batches {} vertices {}",
            stats.calls,stats.passes,stats.published,stats.missing,stats.overflow,stats.skipped,stats.unavailable,
            stats.rejected,stats.submitted,stats.vertices);
    }
    blockEvents=droppedEvents=fragments=peakObjects=blockContacts=terrainReads=0;
    miningTotals={};
    blastCount=blastBodies=0;
    auto const& s=blockAudio.stats;
    if(s.crossings) ll::mod::NativeMod::current()->getLogger().info(
        "Block audio contacts {} lookups {} started {} missing {} limited {} unavailable {}",
        s.crossings,s.lookups,s.played,s.missing,s.limited,s.unavailable);
    if(s.crossings) ll::mod::NativeMod::current()->getLogger().info(
        "Block audio delayed {} discarded {} silent {} pending {}",s.delayed,s.discarded,s.silent,blockAudio.queued());
    if(s.crossings) ll::mod::NativeMod::current()->getLogger().info(
        "Block audio released {} delay ticks {} muted impacts {} peak gain {:.4f}",
        s.delivered,s.delayedTicks,s.muted,s.peakGain);
    if(windApplied || windSheltered || windUnavailable)
        ll::mod::NativeMod::current()->getLogger().info(
            "Debris wind applied {} sheltered {} unavailable {} limited {} woken {}",
            windApplied,windSheltered,windUnavailable,windLimited,windWoken);
    windApplied=windSheltered=windUnavailable=windLimited=windWoken=0;
    ll::mod::NativeMod::current()->getLogger().info(
        "Grab input {} taps {} rejected player {} actor {} view {} no bodies {}",
        grabInput.grip.presses,grabInput.grip.taps,grabInput.grip.rejectedPlayer,grabInput.grip.rejectedActor,
        grabInput.grip.rejectedView,grabInput.grip.noBodies);
        ll::mod::NativeMod::current()->getLogger().info(
            "Debris grabs {} missed {} cancelled {} reads {}",grabInput.grip.picked,
            grabInput.grip.missed,grabInput.grip.cancelled,grabInput.grip.reads);
    blockAudio.stats={};
    auto const& expiry=blockEffects.stats;
    if(expiry.bodies || expiry.unavailable) ll::mod::NativeMod::current()->getLogger().info(
        "Block expiry bodies {} rows {} passed {} unsupported {} particles {} limited {} delayed {} played {} unavailable {}",
        expiry.bodies,expiry.rows,expiry.passed,expiry.unsupported,expiry.particles,expiry.limited,expiry.delayed,
        expiry.played,expiry.unavailable);
    blockEffects.stats={};
    if(splashAudio.requests) ll::mod::NativeMod::current()->getLogger().info(
        "Splash audio requests {} muted or invalid {} out of range {} delayed {} started {} failed {}",
        splashAudio.requests,splashAudio.muted,splashAudio.outOfRange,splashAudio.delayed,
        splashAudio.started,splashAudio.failed);
    splashAudio={};
    if(weatherTicks) ll::mod::NativeMod::current()->getLogger().info(
        "Weather ticks {} peak {} average {} us max {} us (simulate {} publish {} us, count {} to {}) {}",
        weatherTicks,weatherPeak,weatherMicros/weatherTicks,peakWeatherMicros,slowestWeather.simulation,
        peakWeatherMicros-slowestWeather.simulation,slowestWeather.before,slowestWeather.after,weather_particles::diagnostics());
    slowestWeather={};
    weatherTicks=weatherMicros=peakWeatherMicros=0;
    weatherPeak=0;
    clearTransientLocked();
}
void clearTransientLocked(bool seek) {
    replay::water::clear();
    if(!seek)waveHistory.clear();
    if(seek)rainHistory.leave(weatherScene);
    else rainHistory={};
    if(settings.replaceStockPrecipitation)updatePrecipitationGate(nullptr,false);
    if(!seek) debris::forgetDefinition();
    debris::resetExportView();
    replayViewTicks=0;
    viewSample={};
    fishing::reset();
    leads::reset();
    banners::reset();
    wearables::reset();
    vegetation::reset();
    throwable::reset();
    item_effects::reset();
    ragdoll::native::reset();
    oceanWind={};
    debris::clearRender();
    debris::mining::probe::leave();
    miningObserver.reset();
    grabInput.reset(blockAudio.joint);
    blockAudio.reset();
    blockEffects.reset();
    blocksClient.reset();
    liquid::reset();
    smoke::reset(seek);
    relay.reset();
    sentMarkers=markerSequence=0;
    pickAttempted=false;
    advanceSplashAudio(0);
    stopWindAudio();
    contacts = {};
    weatherBudget = {};
    weather_particles::clear();
    weatherScene = {};
    field = {};
    clearWind();
    clearSurface();
    snowChanges.apply(0);
    tracks = {};
    snowFrame.clear();
    clearSnow();
    ocean = {};
    clearWaterCamera();
    clearPoses();
}
void resetScene() {
    std::lock_guard lock(sceneGuard);
    pendingWaterMesh=false;
    timeline={};
    controls::reset();
    clearSceneLocked();
}
}

PlaybackState replay::current() {
    HMODULE module{};
    if(!GetModuleHandleExW(0,L"playback.dll",&module)) return {};
    auto acquire=std::bit_cast<decltype(&playback_acquire_api)>(GetProcAddress(module,"playback_acquire_api"));
    auto state=snapshot(acquire?acquire(PLAYBACK_API_VERSION):nullptr);
    FreeLibrary(module);
    return state;
}

bool startEffects(ClientEffects config) {
    std::error_code ec;
    logViews=config.replaceStockPrecipitation && std::filesystem::is_regular_file(
        ll::mod::NativeMod::current()->getConfigDir()/"sample-views.enabled",ec);
    settings = config;
    try {
        settings.performanceLimits=performance::load(ll::mod::NativeMod::current()->getConfigDir());
    } catch(std::exception const& error) {
        ll::mod::NativeMod::current()->getLogger().warn("Using default performance limits. {}",error.what());
    }
    if(settings.renderSnow && settings.snow.snowPhysics)
        snowDensity=snow_terrain::SnowModulation(settings.snow.snowQuality==0 ? 2 : 4);
    auto& bus = ll::event::EventBus::getInstance();
    if (!exitSubscription)
        exitSubscription = bus.emplaceListener<ll::event::ClientExitLevelEvent>(
            [](ll::event::ClientExitLevelEvent&) { resetScene(); });
    if (!exitSubscription) return false;
    if (!subscription) subscription = bus.emplaceListener<ll::event::ClientLevelTickEvent>(onTick);
    if (!subscription && bus.removeListener(exitSubscription)) exitSubscription.reset();
    if (subscription && config.replaceStockPrecipitation && config.surface.nativePrecipitation &&
        config.weather.weatherParticles && !enablePrecipitationGate())
        ll::mod::NativeMod::current()->getLogger().warn("Stock precipitation layer remains active");
    if(subscription && config.snow.snowPhysics && config.snow.snowTracks && !snowEdits) {
        snowEdits=bus.emplaceListener<ll::event::BlockChangedEvent>(
            [](ll::event::BlockChangedEvent const& event){snowChanges.changed(event);});
        if(!snowEdits) ll::mod::NativeMod::current()->getLogger().warn("Snow changes use periodic checks");
    }
    if (subscription && config.renderSnow && config.snow.snowPhysics &&
        !enableSnowRenderer({config.snow.snowQuality,config.appearance.snowType==0,config.appearance.snowSmoothShading,
                             config.appearance.grassSnowy,config.appearance.snowThickness,config.appearance.snowLOD2}))
        ll::mod::NativeMod::current()->getLogger().warn("Snow mesh unavailable on this client");
    weatherRenderer=subscription && config.replaceStockPrecipitation && config.surface.nativePrecipitation &&
        config.weather.weatherParticles && debris::enableRender(debris::RenderMode::Atlas);
    if(subscription && config.blocks) {
        config.blocks->apply(blocksClient.world.config);
        blocksActive=blocksClient.enable() && (weatherRenderer || debris::enableRender(debris::RenderMode::Atlas));
        if(blocksActive) {
            auto& log=ll::mod::NativeMod::current()->getLogger();
            if(!grabInput.enable(config.blocks->grabKeyCode)) log.warn("Debris grab binding unavailable");
            else log.info("Debris grab binding loaded, enabled {}",config.blocks->grabKeyCode!=0);
        }
        if(!blocksActive) {
            blocksClient.disable();
            ll::mod::NativeMod::current()->getLogger().warn("Block rendering unavailable");
        }
    }
    if(blocksActive) debris::mining::probe::start();
    if(subscription) controls::start(ll::mod::NativeMod::current()->getConfigDir(),
                                    config.blocks?config.blocks->grabKeyCode:0,blocksActive);
    if(subscription && !flames::start(ll::mod::NativeMod::current()->getConfigDir()/"fire.json"))
        ll::mod::NativeMod::current()->getLogger().warn("Custom fire unavailable. Keeping stock effects.");
    if(subscription && (!debris::enableRender(debris::RenderMode::Atlas) ||
        !smoke::start(ll::mod::NativeMod::current()->getConfigDir()/"smoke.json")))
        ll::mod::NativeMod::current()->getLogger().warn("Smoke unavailable. Keeping stock particles.");
    if(subscription && !liquid::start(config.liquidSettings))
        ll::mod::NativeMod::current()->getLogger().warn("Liquid source input is only partially available");
    return subscription != nullptr;
}

bool stopEffects() {
    if(!controls::stop()) return false;
    if(!smoke::stop() || !flames::stop()) return false;
    if(!stopSnowCameraClip()) return false;
    if(!grabInput.disable(blockAudio.joint)) return false;
    if(!debris::disableRender() || !blocksClient.disable()) return false;
    blocksActive=weatherRenderer=false;
    if(!liquid::stop() || !disableWaterPick() || !disablePrecipitationGate() || !disableSnowRenderer()) return false;
    auto& bus = ll::event::EventBus::getInstance();
    if(snowEdits && !bus.removeListener(snowEdits)) return false;
    snowEdits.reset();
    if (subscription && !bus.removeListener(subscription)) return false;
    subscription.reset();
    if (exitSubscription && !bus.removeListener(exitSubscription)) return false;
    exitSubscription.reset();
    resetScene();
    return debris::mining::probe::stop();
}
}
