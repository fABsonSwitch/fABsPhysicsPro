#pragma once
#include "client/LiquidRuntime.h"
#include "Performance.h"
#include "Sprint.h"
#include "BlockDebrisRules.h"
#include <memory>
#include "WeatherModel.h"
#include "SnowSettings.h"
#include "SurfaceSettings.h"
#include "SurfaceClock.h"
class Level;
class Actor;
namespace physics_pro {
struct WaterEffects {
    int version = 1;
    float oceanParticleAlpha = 0.5f;
    float oceanSplashVolumeNew = 1.f;
    bool localSplashPack = false;
};
struct Fabric {
    int version=1;
    bool bannerPhysics=true;
    float bannerPhysicsRange=48.f;
    bool leashPhysics=true;
    float leashLength=3.f;
    bool fishingRodPhysics=true;
    float fishingLineLength=12.f;
    bool clothSmoothShading=false;
    bool capePhysics=true;
};
struct ClientEffects {
    bool oceanPhysics, oceanParticles;
    DebrisConfig debris;
    WeatherConfig weather;
    SnowConfig snow;
    SurfaceConfig surface;
    ExportedOcean pack{};
    bool oceanAdjustHitbox=false;
    bool oceanStickyEntities=false;
    WaterEffects water{};
    float windVolume=0.f;
    bool replaceStockPrecipitation=false;
    bool renderSnow=false;
    bool oceanTessellation=true;
    int oceanTessellationDistance=64;
    bool enhancedSeafoam=true;
    liquid::Settings liquidSettings{};
    std::shared_ptr<debris::RuleBook> blocks;
    SnowAppearance appearance{};
    Fabric fabric{};
    performance::Limits performanceLimits{};
};
bool startEffects(ClientEffects config);
bool stopEffects();
Actor* cameraActor(Level& level);
struct SprintStats {uint64_t spawned{},airborne{},full{},fallback{};};
void sprintDebris(Level& level, Actor& actor, Vector eye, DebrisConfig const& config, float (*unit)(),
                  debris::World* world,SprintStats& stats);
class WeatherScene;
class WindDomain;
void updateWeatherEffects(Level& level, Actor& camera, Vector eye, ClientEffects const& settings,
                          WeatherBudget& budget, WeatherScene& scene, WindDomain& field, float (*unit)(),bool batched,
                          uint64_t windTick,float (*impactUnit)(),bool preview=false);
}
