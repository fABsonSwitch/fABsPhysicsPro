#include "BoatRegistry.h"
#include "ll/api/mod/RegisterHelper.h"
#ifdef LL_PLAT_C
#include "client/Effects.h"
#include "client/WaterLibrary.h"
namespace physics_pro::dropped {bool start();bool stop();}
#include "client/RagdollCapture.h"
#include "client/ItemEffects.h"
#include "client/ThrowableEffects.h"
#include "client/Wearables.h"
#include "client/Vegetation.h"
#include "client/Banners.h"
#include "client/Leads.h"
#include "client/Fishing.h"
#include "client/PhysicsMenu.h"
#include "client/BlockDebrisRender.h"
#include "BlockDebrisConfig.h"
#include "PhysicsMenuStore.h"
#include "client/CameraWater.h"
#include "client/BoatRender.h"
#include "ll/api/Config.h"
#endif

namespace physics_pro {
namespace debris::collapse {bool enable();bool disable();}
#ifdef LL_PLAT_C
bool enableOceanTerrain(std::filesystem::path const&,ExportedOcean&);
bool disableOceanTerrain();
extern "C" __declspec(dllexport) char const fABsPhysicsPro_ClientBuild[] = "26.60.14";
#elif defined(LL_PLAT_S)
extern "C" __declspec(dllexport) char const fABsPhysicsPro_ServerBuild[] = "26.60.14";
#else
#error Unknown target
#endif

class Mod {
public:
    static Mod& instance() {
        static Mod mod;
        return mod;
    }
    bool load() {
        auto& mod=*ll::mod::NativeMod::current();
        constexpr auto version="1.0.1-beta.2";
        mod.getLogger().info("fABs’ Physics Pro | Boat API v1 | {}",version);
#ifdef LL_PLAT_C
        try {
            auto result=water_library::selectPack(mod.getModDir(),version);
            if(!result.empty()) mod.getLogger().info("Water library: {}",result);
        } catch(std::exception const& e) {
            mod.getLogger().warn("Water library skipped: {}",e.what());
        }
#endif
        return true;
    }
    bool enable() {
#ifdef LL_PLAT_C
        struct Settings {
            int version = 1;
            bool oceanPhysics = true;
            bool oceanParticles = true;
        } config;
        struct Mobs {
            int version=1;
            bool ragdolls=true;
            bool pvpServerCompatibility=false;
            bool breakable=false;
            int mobPhysicsType=-1;
            bool mobTriangleShader=false;
            float jointBreakForce=1.f;
            float jointBlood=1.f;
        } mobs;
        struct Detail {
            int version = 1;
            bool oceanTessellation = true;
            int oceanTessellationDistance = 64;
            bool enhancedSeafoam = true;
            float oceanWaveHeightMultiplier = 1.0f;
            float oceanBaseSpeed = 1.0f;
            float oceanHorizontalWaveScale = 1.0f;
            float oceanWeatherClear = 0.0f;
            float oceanWeatherRain = 0.75f;
            float oceanWeatherThunder = 0.25f;
            float oceanFoamAmount = 0.8f;
            float oceanFoamOpacity = 0.5f;
        } detail;
        struct Targeting {
            int version = 1;
            bool oceanAdjustHitbox = false;
        } targeting;
        struct Buoyancy {
            int version = 1;
            bool oceanStickyEntities = false;
        } buoyancy;
        struct Overlay {
            int version = 1;
            bool replaceStockPrecipitation = true;
        } overlay;
        struct SnowDisplay {
            int version = 1;
            bool renderSnow = true;
        } display;
        WaterEffects water;
        liquid::Settings liquids;
        std::shared_ptr<debris::RuleBook> blocks;
        struct WindSound {
            int version = 1;
            float windVolume = 0.f;
        } wind;
        Fabric fabric;
        DebrisConfig debris;
        WeatherConfig weather;
        SnowConfig snow;
        SnowAppearance appearance;
        SurfaceConfig surface;
        auto& mod = *ll::mod::NativeMod::current();
        try {
            auto const path = mod.getConfigDir() / "config.json";
            std::filesystem::create_directories(path.parent_path());
            // New v1 options are additive. Keep old files and user choices intact.
            auto loadAdditive=[&](auto& settings,char const* filename,char const* addedField=nullptr) {
                using Json=nlohmann::ordered_json;
                auto const file=mod.getConfigDir()/filename;
                if(!std::filesystem::exists(file)) return ll::config::saveConfig(settings,file);
                auto content=ll::file_utils::readFile(file);
                if(!content || content->empty()) return false;
                auto data=ll::config::ParseType<Json>{}(*content);
                if(!data.is_object() || data.value("version",0)!=1) return false;
                auto merged=ll::reflection::serialize<Json>(settings).value();
                // Some v1 documents still require every original field.
                if(addedField) merged=Json::object({{addedField,merged.at(addedField)}});
                merged.update(data);
                ll::reflection::deserialize(settings,merged).value();
                return true;
            };
            if(!loadAdditive(fabric,"cloth.json") ||
               !(fabric.bannerPhysicsRange>=0.f && fabric.bannerPhysicsRange<=512.f &&
                 fabric.leashLength>=.1f && fabric.leashLength<=30.f &&
                 fabric.fishingLineLength>=.1f && fabric.fishingLineLength<=30.f)) {
                mod.getLogger().error("Invalid cloth settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(config, path) || !loadAdditive(mobs,"mobs.json")) {
                mod.getLogger().error("Cannot read version 1 boat or mob settings. File left unchanged.");
                return false;
            }
            if (!loadAdditive(detail,"ocean-detail.json") ||
                detail.oceanTessellationDistance<16 || detail.oceanTessellationDistance>512) {
                mod.getLogger().error("Ocean detail distance must be between 16 and 512 blocks. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(targeting, mod.getConfigDir() / "targeting.json")) {
                mod.getLogger().error("Cannot read version 1 targeting settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(buoyancy, mod.getConfigDir() / "buoyancy.json")) {
                mod.getLogger().error("Cannot read version 1 buoyancy settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(display, mod.getConfigDir() / "snow-render.json")) {
                mod.getLogger().error("Invalid version 1 snow display settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(overlay, mod.getConfigDir() / "weather-overlay.json")) {
                mod.getLogger().error("Invalid version 1 weather overlay settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(wind, mod.getConfigDir() / "wind-audio.json") ||
                !(wind.windVolume >= 0.f && std::isfinite(wind.windVolume))) {
                mod.getLogger().error("Invalid version 1 wind audio settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(water, mod.getConfigDir() / "water-effects.json") ||
                !(water.oceanParticleAlpha >= 0 && water.oceanParticleAlpha <= 1) ||
                !(water.oceanSplashVolumeNew >= 0 && std::isfinite(water.oceanSplashVolumeNew))) {
                mod.getLogger().error("Invalid version 1 water effect settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(debris, mod.getConfigDir() / "debris.json") ||
                !std::isfinite(debris.blockPhysicsRange) || debris.blockPhysicsRange < 0) {
                mod.getLogger().error("Cannot read version 1 debris settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(weather, mod.getConfigDir() / "weather.json") || !validWeather(weather)) {
                mod.getLogger().error("Invalid version 1 weather settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(snow, mod.getConfigDir() / "snow.json") || !validSnow(snow)) {
                mod.getLogger().error("Invalid version 1 snow settings. File left unchanged.");
                return false;
            }
            if (!ll::config::loadConfig(appearance, mod.getConfigDir() / "snow-shapes.json") ||
                !validSnowAppearance(appearance)) {
                mod.getLogger().error("Invalid version 1 snow shape settings. File left unchanged.");
                return false;
            }
            auto const blockFile=mod.getConfigDir() / debris::config::nativeName;
            if(std::filesystem::exists(blockFile)) {
                try {
                    auto const bytes=menu::contents(blockFile);
                    auto data=menu::Json::parse(bytes);
                    if(debris::config::upgradeUntouched(data)){
                        menu::replaceFile(blockFile,bytes,data.dump(2)+"\n");
                        mod.getLogger().info("Applied compact block fragments to an unchanged default profile");
                    }
                } catch(std::exception const& e) {
                    mod.getLogger().warn("Retaining existing debris profile. {}",e.what());
                }
            }
            blocks=std::make_shared<debris::RuleBook>(debris::config::loadOrCreate(blockFile));
            mod.getLogger().info("Block rules {} animations {} aliases {}",blocks->blocks.size(),
                                 blocks->animations.size(),blocks->aliases.size());
            // Version 1 predates short mouse clicks. Upgrade in memory, preserving
            // the existing file and validating every original field as before.
            bool upgradedLiquid=false;
            auto migrateLiquid=[&](liquid::Settings& defaults,nlohmann::ordered_json& data) {
                if(!data.is_object() || !data.contains("version") || data.at("version")!=1) return false;
                data["version"]=defaults.version;
                if(!data.contains("quickUseMouseButton")) data["quickUseMouseButton"]=defaults.quickUseMouseButton;
                upgradedLiquid=true;
                return true;
            };
            if((!ll::config::loadConfig(liquids, mod.getConfigDir() / "liquids.json",migrateLiquid) &&
                !upgradedLiquid) || !liquids.valid()) {
                mod.getLogger().error("Invalid liquid settings. File left unchanged.");
                return false;
            }
            if (!loadAdditive(surface,"surface.json","rainSplashesPerTick") || !validSurface(surface)) {
                mod.getLogger().error("Invalid version 1 surface settings. File left unchanged.");
                return false;
            }
        } catch (std::exception const& e) {
            mod.getLogger().error("Error reading client settings: {}", e.what());
            return false;
        }
        auto const tuned=ocean_packets::snapped({
            detail.oceanWaveHeightMultiplier,
            detail.oceanBaseSpeed,
            detail.oceanHorizontalWaveScale,
            detail.oceanWeatherClear,
            detail.oceanWeatherRain,
            detail.oceanWeatherThunder,
            detail.oceanFoamAmount,
            detail.oceanFoamOpacity,
        });
        if(!tuned) {
            mod.getLogger().error("Invalid wave settings in ocean-detail.json. File left unchanged.");
            return false;
        }
        ExportedOcean pack{};
        if (config.oceanPhysics && enableOceanTerrain(mod.getModDir(),pack)) {
            // Arke may first select a compatible pack after the world opens.
            // Retain the configured controls even while the hooks are dormant.
            pack.waves=*tuned;
            if(pack.controls) {
                mod.getLogger().info("FFT controls height {} speed {} scale {} foam {} opacity {} weather {} {} {}",
                    tuned->height,tuned->speed,tuned->scale,tuned->foamAmount,tuned->foamOpacity,
                    tuned->clear,tuned->rain,tuned->thunder);
            }
            if(!enableWaterCamera() || !enableBoatRender(pack.tickClock ? BoatRenderMode::Tilt : BoatRenderMode::Observe)) {
                disableWaterCamera();
                disableOceanTerrain();
                return false;
            }
        }
        bool const items=std::filesystem::exists(mod.getConfigDir()/"item-masks.json");
        bool const clothPresent=fabric.capePhysics;
        bool const projectilesPresent=std::filesystem::exists(mod.getConfigDir()/"projectiles.bin");
        leads::setup(fabric.leashPhysics,fabric.leashLength);
        if (!startEffects({config.oceanPhysics, config.oceanParticles, debris, weather, snow, surface,pack,targeting.oceanAdjustHitbox, buoyancy.oceanStickyEntities,water,wind.windVolume,overlay.replaceStockPrecipitation,display.renderSnow,detail.oceanTessellation,detail.oceanTessellationDistance,detail.enhancedSeafoam,liquids,blocks,appearance,fabric})) {
            disableBoatRender();
            disableWaterCamera();
            disableOceanTerrain();
            return false;
        }
#endif
        if (!debris::collapse::enable()) {disable();return false;}
#ifdef LL_PLAT_C
        if(fabric.fishingRodPhysics && !fishing::start(fabric.fishingLineLength)) {disable();return false;}
        if(fabric.bannerPhysics && !banners::start(fabric.bannerPhysicsRange,fabric.clothSmoothShading)) {disable();return false;}
        if(!vegetation::start(mod.getConfigDir()/"dynamic-blocks.json") ||
           (vegetation::active() && !debris::enableRender(debris::RenderMode::Atlas))) {disable();return false;}
        if(clothPresent && (!debris::enableRender(debris::RenderMode::Atlas) || !wearables::start())) {disable();return false;}
        if(projectilesPresent && (!debris::enableRender(debris::RenderMode::Atlas) || !throwable::start())) {disable();return false;}
        if(items && (!debris::enableRender(debris::RenderMode::Atlas) || !item_effects::start())) {disable();return false;}
        if(!dropped::start()){disable();return false;}
        if(mobs.ragdolls && (!debris::enableRender(debris::RenderMode::Atlas) || !ragdoll::native::start(mobs.breakable,mobs.jointBreakForce,mobs.mobPhysicsType,mobs.mobTriangleShader && pack.tickClock && pack.triangles,mobs.jointBlood,mobs.pvpServerCompatibility))) {disable();return false;}
#endif
        enableBoats();
#ifdef LL_PLAT_C
        menu::start(mod.getConfigDir());
#endif
        return true;
    }
    bool disable() {
#ifdef LL_PLAT_C
        menu::stop();
#endif
        if (!debris::collapse::disable()) return false;
#ifdef LL_PLAT_C
        if(!fishing::stop())return false;
        if(!banners::stop())return false;
        if(!wearables::stop())return false;
        if(!vegetation::stop())return false;
        if (!throwable::stop()) return false;
        if (!item_effects::stop()) return false;
        if (!dropped::stop()) return false;
        if (!ragdoll::native::stop()) return false;
        if (!disableBoatRender()) return false;
        if (!disableWaterCamera()) return false;
        if (!disableOceanTerrain()) return false;
        if (!stopEffects()) return false;
#endif
        disableBoats();
        return true;
    }
    bool unload() { return disable(); }
};
}
LL_REGISTER_MOD(physics_pro::Mod, physics_pro::Mod::instance());
