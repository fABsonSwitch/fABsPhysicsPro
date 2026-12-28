#pragma once
#include "PhysicsMenuSchema.h"
#include "client/Effects.h"
#include <bitset>

namespace physics_pro::menu {
// Only fields read by the simulation at a tick boundary are eligible here.
// Renderer hooks, mesh layouts and resource imports retain their startup values.
struct Binding {
    size_t index;
    void (*write)(ClientEffects&,double);
};
consteval Binding bindSetting(std::string_view file,std::string_view path,void (*write)(ClientEffects&,double)) {
    for(size_t i=0;i<std::size(options);++i)
        if(file==options[i].file && path==options[i].path) return {i,write};
    throw "No corresponding menu field";
}
template<class T> void assign(T& field,double value){field=static_cast<T>(value);}
inline constexpr Binding bindings[]={
    bindSetting("performance.json","/cpuThreads",
        [](ClientEffects& s,double v){assign(s.performanceLimits.cpuThreads,v);}),
    bindSetting("performance.json","/clothThreads",
        [](ClientEffects& s,double v){assign(s.performanceLimits.clothThreads,v);}),
    bindSetting("performance.json","/cleanupOutsideRange",
        [](ClientEffects& s,double v){assign(s.performanceLimits.cleanupOutsideRange,v);}),
    bindSetting("performance.json","/collisionChecksPerBody",
        [](ClientEffects& s,double v){assign(s.performanceLimits.collisionChecksPerBody,v);}),
    bindSetting("performance.json","/weatherParticles",
        [](ClientEffects& s,double v){assign(s.performanceLimits.weatherParticles,v);}),
    bindSetting("performance.json","/weatherSpawnsPerTick",
        [](ClientEffects& s,double v){assign(s.performanceLimits.weatherSpawnsPerTick,v);}),
    bindSetting("performance.json","/activeBanners",
        [](ClientEffects& s,double v){assign(s.performanceLimits.activeBanners,v);}),
    bindSetting("debris.json","/sprintingPhysicsParticles",
        [](ClientEffects& s,double v){assign(s.debris.sprintingPhysicsParticles,v);}),
    bindSetting("debris.json","/blockPhysicsRange",
        [](ClientEffects& s,double v){assign(s.debris.blockPhysicsRange,v);}),
    bindSetting("config.json","/oceanParticles",
        [](ClientEffects& s,double v){assign(s.oceanParticles,v);}),
    bindSetting("water-effects.json","/oceanParticleAlpha",
        [](ClientEffects& s,double v){assign(s.water.oceanParticleAlpha,v);}),
    bindSetting("water-effects.json","/oceanSplashVolumeNew",
        [](ClientEffects& s,double v){assign(s.water.oceanSplashVolumeNew,v);}),
    bindSetting("water-effects.json","/localSplashPack",
        [](ClientEffects& s,double v){assign(s.water.localSplashPack,v);}),
    bindSetting("buoyancy.json","/oceanStickyEntities",
        [](ClientEffects& s,double v){assign(s.oceanStickyEntities,v);}),
    bindSetting("ocean-detail.json","/oceanTessellation",
        [](ClientEffects& s,double v){assign(s.oceanTessellation,v);}),
    bindSetting("ocean-detail.json","/oceanTessellationDistance",
        [](ClientEffects& s,double v){assign(s.oceanTessellationDistance,v);}),
    bindSetting("ocean-detail.json","/enhancedSeafoam",
        [](ClientEffects& s,double v){assign(s.enhancedSeafoam,v);}),
    bindSetting("surface.json","/oceanRipples",
        [](ClientEffects& s,double v){assign(s.surface.oceanRipples,v);}),
    bindSetting("surface.json","/oceanRainPuddleAmount",
        [](ClientEffects& s,double v){assign(s.surface.oceanRainPuddleAmount,v);}),
    bindSetting("surface.json","/oceanRainDropParticles",
        [](ClientEffects& s,double v){assign(s.surface.oceanRainDropParticles,v);}),
    bindSetting("surface.json","/rainSplashesPerTick",
        [](ClientEffects& s,double v){assign(s.surface.rainSplashesPerTick,v);}),
    bindSetting("surface.json","/particleRainOpacity",
        [](ClientEffects& s,double v){assign(s.surface.particleRainOpacity,v);}),
    bindSetting("surface.json","/particleSnowOpacity",
        [](ClientEffects& s,double v){assign(s.surface.particleSnowOpacity,v);}),
    bindSetting("surface.json","/particleDustOpacity",
        [](ClientEffects& s,double v){assign(s.surface.particleDustOpacity,v);}),
    bindSetting("weather.json","/weatherRainParticleAmount",
        [](ClientEffects& s,double v){assign(s.weather.weatherRainParticleAmount,v);}),
    bindSetting("weather.json","/weatherThunderParticleAmount",
        [](ClientEffects& s,double v){assign(s.weather.weatherThunderParticleAmount,v);}),
    bindSetting("weather.json","/extraParticlesPerTick",
        [](ClientEffects& s,double v){assign(s.weather.extraParticlesPerTick,v);}),
    bindSetting("weather.json","/windPhysics",
        [](ClientEffects& s,double v){assign(s.weather.windPhysics,v);}),
    bindSetting("weather.json","/weatherClearStrength",
        [](ClientEffects& s,double v){assign(s.weather.weatherClearStrength,v);}),
    bindSetting("weather.json","/weatherRainStrength",
        [](ClientEffects& s,double v){assign(s.weather.weatherRainStrength,v);}),
    bindSetting("weather.json","/weatherThunderStrength",
        [](ClientEffects& s,double v){assign(s.weather.weatherThunderStrength,v);}),
    bindSetting("snow.json","/snowTrackDistance",
        [](ClientEffects& s,double v){assign(s.snow.snowTrackDistance,v);}),
    bindSetting("snow.json","/snowTrackEntities",
        [](ClientEffects& s,double v){assign(s.snow.snowTrackEntities,v);}),
    bindSetting("wind-audio.json","/windVolume",
        [](ClientEffects& s,double v){assign(s.windVolume,v);}),
    bindSetting("liquids.json","/liquidComputeSoundVolume",
        [](ClientEffects& s,double v){assign(s.liquidSettings.liquidComputeSoundVolume,v);}),
    bindSetting("cloth.json","/bannerPhysicsRange",
        [](ClientEffects& s,double v){assign(s.fabric.bannerPhysicsRange,v);}),
    bindSetting("cloth.json","/clothSmoothShading",
        [](ClientEffects& s,double v){assign(s.fabric.clothSmoothShading,v);}),
    bindSetting("cloth.json","/fishingLineLength",
        [](ClientEffects& s,double v){assign(s.fabric.fishingLineLength,v);}),
    bindSetting("cloth.json","/leashPhysics",
        [](ClientEffects& s,double v){assign(s.fabric.leashPhysics,v);}),
    bindSetting("cloth.json","/leashLength",
        [](ClientEffects& s,double v){assign(s.fabric.leashLength,v);}),
    bindSetting("block-debris.json","/client/maxPhysicsObjects",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->settings.maxObjects,v);}),
    bindSetting("block-debris.json","/client/playbackSpeed",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->settings.playback,v);}),
    bindSetting("block-debris.json","/client/minecraftBlockBreakParticles",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->stockParticles,v);}),
    bindSetting("block-debris.json","/client/crackPhysicsParticles",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->cracks,v);}),
    bindSetting("block-debris.json","/client/serverBlockPhysicsParticles",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->serverParticles,v);}),
    bindSetting("block-debris.json","/client/blockPhysicsRange",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->settings.range,v);}),
    bindSetting("block-debris.json","/client/soundVolume",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->soundVolume,v);}),
    bindSetting("block-debris.json","/client/blockSettings/Physics Type",
        [](ClientEffects& s,double v){if(s.blocks)s.blocks->settings.main.mode=static_cast<debris::Mode>(unsigned(v));}),
    bindSetting("block-debris.json","/client/blockSettings/Lifetime",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->settings.main.lifetime,v);}),
    bindSetting("block-debris.json","/client/blockSettings/Lifetime Variance",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->settings.main.variance,v);}),
    bindSetting("block-debris.json","/client/blockSettings/Scale",
        [](ClientEffects& s,double v){if(s.blocks)assign(s.blocks->settings.main.scale,v);}),

};
inline bool live(size_t index) {
    for(auto const& b:bindings) if(b.index==index) return true;
    return false;
}
struct Changes {
    std::bitset<std::size(options)> dirty;
    std::array<double,std::size(options)> values{};
    bool set(size_t i,double value) {
        if(!live(i) || !options[i].control.accepts(value)) return false;
        dirty.set(i);
        values[i]=options[i].control.encode(value);
        return true;
    }
    void apply(ClientEffects& s) const {
        for(auto const& b:bindings) if(dirty[b.index]) b.write(s,values[b.index]);
    }
};
}
