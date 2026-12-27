#include "BoatRegistry.h"
#include "BoatWater.h"
#include "SnowTracks.h"
#include "WeatherScene.h"
#include "WindDomain.h"
#include "client/Effects.h"
#include "client/CameraWater.h"
#include "client/WaterPick.h"
#include "client/BoatRender.h"
#include "ll/api/mod/NativeMod.h"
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

namespace physics_pro {
namespace {
ll::event::ListenerPtr subscription, exitSubscription;
std::mutex sceneGuard;
WaterContacts contacts;
BoatWater ocean;
ClientEffects settings{};
bool pickAttempted{};
WeatherBudget weatherBudget;
WeatherScene weatherScene;
WindDomain field;
SnowTracks tracks;
std::vector<FppSnowBlockV1> snowFrame;
Vector vector(Vec3 const& v) { return {v.x, v.y, v.z}; }
Vec3 native(Vector v) { return {float(v.x), float(v.y), float(v.z)}; }
float unit() {
    static thread_local std::minstd_rand random{std::random_device{}()};
    return std::generate_canonical<float, 24>(random);
}

struct BedrockWater {
    BlockSource& blocks;
    int bottom, top;

    Cell block(int x, int y, int z) const {
        if (y < bottom || y >= top) return Cell::Other;
        auto const& b = blocks.getBlock(BlockPos{x,y,z});
        using MaterialType = SharedTypes::v1_26_20::MaterialType;
        if (b.getMaterial().mType == MaterialType::Air) return Cell::Air;
        if (b.getMaterial().mType == MaterialType::Water) {
            auto const& name = b.getTypeName();
            if (name == "minecraft:water" || name == "water") return Cell::StillWater;
        }
        return Cell::Other;
    }

    int operator()(int x, int y, int z) const {
        if (!blocks.hasChunksAt(BlockPos{x,y,z}, 0, false)) return 0;
        return clearDepth(x, y, z, [&](int bx, int by, int bz) { return block(bx,by,bz); });
    }
};

void finishSnow(Dimension& dimension) {
    auto& blocks=dimension.getBlockSourceFromMainChunkSource();
    int const bottom=blocks.getMinHeight(), top=blocks.getMaxHeight();
    tracks.finish([&](SnowKey const& key) {
        BlockPos const p{key[0],key[1],key[2]};
        if (key[1]<bottom || key[1]>=top || !blocks.hasChunksAt(p,0,false)) return 0;
        auto const& block=blocks.getBlock(p);
        auto const& name=block.getTypeName();
        if(name=="minecraft:snow" || name=="snow" || name=="minecraft:powder_snow" || name=="powder_snow") return 8;
        if(name!="minecraft:snow_layer" && name!="snow_layer") return 0;
        AABB buffer{};
        auto const& shape=block.getBlockType().getVisualShape(block,buffer);
        return layerCount(shape.max.y-shape.min.y);
    });
}

void movementRipples(Actor& actor, bool boat, bool airborne) {
    Vector const pos=vector(actor.getFeetPos());
    auto const v=vector(actor.getPosDelta());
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

void onTick(ll::event::ClientLevelTickEvent& event) {
    std::lock_guard lock(sceneGuard);
    auto& level = event.level();
    bool const custom = hasCustomBoats();
    bool const particlesEnabled = settings.oceanParticles && settings.oceanPhysics;
    bool const snowEnabled=settings.snow.snowPhysics && settings.snow.snowTracks;
    auto* camera = cameraActor(level);
    if(camera && settings.pack.tickClock && !pickAttempted) {
        pickAttempted=true;
        if(!enableWaterPick(level,settings.oceanAdjustHitbox))
            ll::mod::NativeMod::current()->getLogger().warn("Ocean targeting unavailable for this client");
    }
    if(settings.pack.tickClock) updateBoatMasks();
    auto* dimensionHere=camera ? &camera->getDimension() : nullptr;
    if(weatherScene.begin(reinterpret_cast<uintptr_t>(dimensionHere))) weatherBudget={};
    Vector const eye = camera ? vector(camera->getEyePos()) : Vector{};
    auto* snowDimension = snowEnabled && camera ? &camera->getDimension() : nullptr;
    bool const sampleSnow=snowEnabled && tracks.begin(reinterpret_cast<uintptr_t>(snowDimension),eye,settings.snow);
    if (snowEnabled && !sampleSnow && tracks.collect(snowFrame)) publishSnow(snowFrame);
    if (camera && (settings.weather.weatherParticles || settings.weather.windPhysics)) {
        updateWeatherEffects(level, *camera, eye, settings, weatherBudget, weatherScene, field, unit);
    } else {
        field.begin(0,0);
        clearWind();
    }
    if (!settings.oceanPhysics && !settings.debris.sprintingPhysicsParticles && !sampleSnow) {
        if(camera) publishSurface(weatherScene); else clearSurface();
        return;
    }
    auto emit = [&](Splash const& splash) {
        level.addParticle(ParticleType::WaterSplash, native(splash.position),
                          native(splash.velocity), 0, nullptr, false);
    };
    contacts.begin(reinterpret_cast<std::uintptr_t>(&level));
    // Advance the visible dimension once per level tick, even between boats.
    auto* active = settings.oceanPhysics ? dimensionHere : nullptr;
    if (active) {
        auto const* weather = active->mWeather.get();
        float const rain = weather ? float(weather->mRainLevel) : 0.f;
        float const thunder = weather ? float(weather->mLightningLevel) : 0.f;
        ocean.begin(reinterpret_cast<std::uintptr_t>(active), fABsPhysicsPro_GetWaveApi(1),
                    rain, thunder, settings.pack, level.getTime());
        if (!settings.pack.tickClock) ocean.anchorAt(eye.x, eye.z);
        else updateWaterCamera(*active,eye.x,eye.y,eye.z,settings.pack,ocean.waveState());
    }
    bool const heave=active && settings.pack.tickClock;
    beginWaterActors(heave?active:nullptr,settings.oceanStickyEntities);
    if(heave && camera) {
        observeWaterActor(*camera);
        if(auto* mount=camera->getVehicle()) observeWaterActor(*mount);
    }
    for (auto* actor : level.getRuntimeActorList()) {
        if (!actor || !actor->isAlive()) continue;
        if(heave && actor!=camera && &actor->getDimension()==active) observeWaterActor(*actor);
        if (sampleSnow && (actor->hasCategory(ActorCategory::Mob) || actor->isPlayer()) &&
            &actor->getDimension()==snowDimension && !(actor->isPlayer() && actor->isSpectator())) {
            auto const& box=actor->getAABB();
            tracks.consider({vector(box.min),vector(box.max),actor->getInterpolatedBodyYaw(1.0f),actor->isPlayer()});
        }
        if (!settings.oceanPhysics && !settings.debris.sprintingPhysicsParticles) continue;
        bool const wet = actor->isInWater();
        if (settings.debris.sprintingPhysicsParticles && !wet && camera && actor->isSprinting()
            && &actor->getDimension() == &camera->getDimension())
            sprintDebris(level,*actor,eye,settings.debris,unit);
        if (!settings.oceanPhysics) continue;
        bool const ripples=settings.surface.oceanRipples && dimensionHere && &actor->getDimension()==dimensionHere;
        if ((particlesEnabled || ripples) && contacts.observe(actor->getRuntimeID().rawID, wet, actor->isUnderLiquid(SharedTypes::v1_26_20::MaterialType::Water))) {
            if(particlesEnabled) {
                emitEntry(vector(actor->getFeetPos()),actor->getPosDelta().y,unit,emit,entityLift(*actor,1.f));
            }
            if(ripples) {
                auto const& box=actor->getAABB();
                weatherScene.entry(vector(actor->getFeetPos()),actor->getPosDelta().y,box.max.x-box.min.x);
            }
        }
        if (!wet) continue;
        auto const type = actor->getEntityTypeId();
        if (type != ActorType::BoatRideable && type != ActorType::ChestBoatRideable
            && !(custom && customBoat(actor->getTypeName()))) {
            if (ripples) movementRipples(*actor,false,false);
            continue;
        }
        if (actor->isImmersedInWater()) continue;
        auto const rotation = actor->getRotation();
        if (!std::isfinite(rotation.x) || !std::isfinite(rotation.y)) continue;
        double const yaw = rotation.y * std::numbers::pi / 180.;
        double const pitch = rotation.x * std::numbers::pi / 180.;
        Vector const forward{-std::sin(yaw)*std::cos(pitch), -std::sin(pitch), std::cos(yaw)*std::cos(pitch)};
        // Unsupported or unloaded water columns retain the base wake.
        WakeInput input{vector(actor->getPosition()), vector(actor->getInterpolatedPosition(0.0f)),
                        vector(actor->getPosDelta()), forward, rotation.y, 0., true, false};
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
                    auto impact = ocean.update(actor->getRuntimeID().rawID, input, y, read);
                    if (particlesEnabled)
                        emitImpact(input.position, impact, 1., {input.velocity.x*0.4,0.,input.velocity.z*0.4}, unit, emit);
                }
            }
        }
        if (ripples) movementRipples(*actor,true,input.inPhysicsAir);
        if (particlesEnabled) emitWake(input, unit, emit);
    }
    if (sampleSnow) {
        finishSnow(*snowDimension);
        if (tracks.collect(snowFrame)) publishSnow(snowFrame);
    }
    if(camera) publishSurface(weatherScene); else clearSurface();
    contacts.finish();
    finishWaterActors();
    if (active) ocean.finish();
    else { ocean = {}; clearPoses(); clearWaterCamera(); }
}

void resetScene() {
    std::lock_guard lock(sceneGuard);
    pickAttempted=false;
    contacts = {};
    weatherBudget = {};
    weatherScene = {};
    field = {};
    clearWind();
    clearSurface();
    tracks = {};
    snowFrame.clear();
    clearSnow();
    ocean = {};
    clearWaterCamera();
    clearPoses();
}
}

bool startEffects(ClientEffects config) {
    settings = config;
    auto& bus = ll::event::EventBus::getInstance();
    if (!exitSubscription)
        exitSubscription = bus.emplaceListener<ll::event::ClientExitLevelEvent>(
            [](ll::event::ClientExitLevelEvent&) { resetScene(); });
    if (!exitSubscription) return false;
    if (!subscription) subscription = bus.emplaceListener<ll::event::ClientLevelTickEvent>(onTick);
    if (!subscription && bus.removeListener(exitSubscription)) exitSubscription.reset();
    return subscription != nullptr;
}

bool stopEffects() {
    if(!disableWaterPick()) return false;
    auto& bus = ll::event::EventBus::getInstance();
    if (subscription && !bus.removeListener(subscription)) return false;
    subscription.reset();
    if (exitSubscription && !bus.removeListener(exitSubscription)) return false;
    exitSubscription.reset();
    resetScene();
    return true;
}
}
