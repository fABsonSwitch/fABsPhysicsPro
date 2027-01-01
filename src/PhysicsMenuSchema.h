#pragma once
#include "Performance.h"
#include "BreakDefaults.h"
#include "LiquidBudget.h"
#include <array>
#include <cmath>
#include <string_view>

namespace physics_pro::menu {
enum class Kind { Toggle, Integer, Slider, Choice };

struct Control {
    Kind kind;
    double initial, low, high;
    double step = 0;
    char const* labels = nullptr;
    // Some main rules skip the Java "inherit" ordinal.
    int skip = -1;
    bool accepts(double n) const {
        return std::isfinite(n) && n>=low && n<=high && (kind==Kind::Slider || n==std::trunc(n));
    }
    double decode(double raw) const {
        if(skip<0 || raw<skip) return raw;
        return raw==skip ? -1 : raw-1;
    }
    double encode(double n) const {return skip>=0 && n>=skip ? n+1 : n;}
};
constexpr Control toggle(bool on) {return {Kind::Toggle,double(on),0,1};}
constexpr Control integer(int n,int lo,int hi) {return {Kind::Integer,double(n),double(lo),double(hi)};}
constexpr Control slider(double n,double lo=0,double hi=1,double step=.01) {return {Kind::Slider,n,lo,hi,step};}
constexpr Control choice(char const* labels,int last,int initial=0,int skip=-1) {
    return {Kind::Choice,double(initial),0,double(last),0,labels,skip};
}
struct Option {
    char const* tab;
    char const* file;
    char const* path;
    char const* label;
    Control control;
    char const* tip = nullptr;
    // A fresh profile and an explicit tab reset can have different values.
    double resetValue = control.initial;
};
constexpr auto mobType=choice("Ragdoll\0Blocky\0Fractured\0Fractured with blood\0Off\0Breakable\0Breakable with blood\0",6,0,5);
constexpr auto model=choice("Voxel\0Round\0Classic\0",2);
constexpr auto impact=choice("Shatter\0Bounce\0Disappear\0",2,1);
constexpr auto volume=slider(1,0,2);
constexpr auto lifetime=slider(4,0,100,.1);
constexpr auto variance=slider(3,0,30,.1);
constexpr auto blockRange=slider(96,0,512,1);
constexpr auto strength=slider(1,0,4);
inline constexpr char const* smokeModes[]={"OFF","PIXELATED","VOLUMETRIC"};
constexpr auto smokeLifetime=slider(60,0,300,.1);
constexpr auto smokeLifetimeSpread=slider(15,0,30,.1);
constexpr auto openAirTime=slider(0,0,100,.1);
constexpr auto openAirSpread=slider(2.5,0,30,.1);
constexpr auto lightSmoke=slider(.56,0,1,.001);
constexpr auto denseSmoke=slider(.364,0,1,.001);

inline constexpr Option options[]={
    {"General","debris.json","/sprintingPhysicsParticles","Sprint particles",toggle(true)},
    {"General","debris.json","/blockPhysicsRange","Sprint range (blocks)",blockRange,"Zero disables sprint particles."},
    {"General","item-depths.json","/itemPhysics","Dropped item physics",toggle(true)},
    {"General","item-depths.json","/itemRotationSpeed","Dropped item rotation speed",slider(1,0,2)},
    {"General","block-debris.json","/client/maxPhysicsObjects","Block object limit",integer(10000,0,30000),
        "The client keeps up to 10,000 bodies. Lowering the limit removes older debris first. Zero clears all debris."},
    {"General","block-debris.json","/client/playbackSpeed","Block simulation speed",slider(1,0,4),
        "Multiplier for block debris only. Zero pauses movement and aging."},
    {"General","block-debris.json","/client/minecraftBlockBreakParticles","Minecraft break particles",toggle(false)},
    {"General","block-debris.json","/client/crackPhysicsParticles","Mining crack particles",toggle(true)},
    {"General","block-debris.json","/client/serverBlockPhysicsParticles","Server block particles",toggle(true)},

    {"Performance","performance.json","/cpuThreads","Physics threads",integer(0,0,jobs::maximum),
        "Parallel liquid pressure calculations. Zero uses one thread per four logical processors. One runs serially."},
    {"Performance","performance.json","/clothThreads","Cloth threads",integer(0,0,jobs::maximum),
        "Parallel cloth simulations. Zero uses one thread per eight logical processors. One runs serially."},
    {"Performance","performance.json","/cleanupOutsideRange","Remove distant debris",toggle(false),
        "Use the Blocks activation range for existing debris. Keeps a held fragment until release."},
    {"Performance","performance.json","/collisionChecksPerBody","Debris collision checks",
        integer(performance::pairMaximum,0,performance::pairMaximum),
        "Pair checks per body in the shared budget for each simulation step. Zero keeps terrain collisions only."},
    {"Performance","performance.json","/weatherParticles","Live weather particles",
        integer(performance::weatherMaximum,1,performance::weatherMaximum),
        "Limit native batched rain, snow and dust. The fallback renderer has its own smaller budget."},
    {"Performance","performance.json","/weatherSpawnsPerTick","Weather spawns per tick",
        integer(performance::weatherMaximum,1,performance::weatherMaximum),
        "Limit how fast the native weather batch fills when a storm starts or the camera moves."},
    {"Performance","performance.json","/activeBanners","Simulated banners",
        integer(performance::bannerMaximum,0,performance::bannerMaximum),
        "Extra banners use normal Minecraft rendering. Zero uses normal rendering for all banners."},

    {"Blocks","block-debris.json","/client/blockSettings/Physics Type","Default break effect",
        choice("Fractured\0Blocky\0Particles\0Off\0Crumbled\0",4,0,4),"Individual block rules can override this choice."},
    {"Blocks","block-debris.json","/client/blockPhysicsRange","Activation range (blocks)",blockRange,
        "Zero stops new breaks. At 320 and above the range is unlimited."},
    {"Blocks","block-debris.json","/client/blockSettings/Lifetime","Lifetime (s)",slider(debris::compact::lifetime,0,100,.1)},
    {"Blocks","block-debris.json","/client/blockSettings/Lifetime Variance","Lifetime variance (s)",slider(debris::compact::variance,0,30,.1)},
    {"Blocks","block-debris.json","/client/blockSettings/Scale","Fragment scale",slider(debris::compact::scale,.05,8)},

    {"Mobs","mobs.json","/ragdolls","Mob death physics",toggle(true),"Enables local death effects for supported models."},
    {"Mobs","mobs.json","/pvpServerCompatibility","PvP server compatibility",toggle(false),"Use death effects for nearby visible mobs and players removed by the server. Ordinary despawns can trigger effects too."},
    {"Mobs","mobs.json","/mobPhysicsType","Death effect",mobType},
    {"Mobs","mobs.json","/jointBreakForce","Joint break force",strength,"For breakable ragdolls."},
    {"Mobs","mobs.json","/jointBlood","Joint blood amount",slider(1,0,5),"For breakable ragdolls with blood."},
    {"Mobs","mob-rules.json","/client/mobSettings/Physics Type","Default death effect",mobType,"Individual mob rules can override this choice."},
    {"Mobs","mob-rules.json","/client/mobSettings/Lifetime","Lifetime (s)",lifetime},
    {"Mobs","mob-rules.json","/client/mobSettings/Lifetime Variance","Lifetime variance (s)",variance},
    {"Mobs","mob-rules.json","/client/mobRagdollLimit","Ragdoll limit",integer(16,1,256)},
    {"Mobs","mob-rules.json","/client/jointBreakForce","Joint break force",strength,"For breakable ragdolls."},
    {"Mobs","mob-rules.json","/client/jointBlood","Joint blood amount",slider(1,0,5),"For breakable ragdolls with blood."},
    {"Mobs","mobs.json","/mobTriangleShader","Triangle shading",toggle(false),"Requires a compatible shader export with triangle support and the tick clock."},

    {"Ocean","config.json","/oceanPhysics","Ocean physics",toggle(true),"Wave rendering requires a compatible Arke pack."},
    {"Ocean","config.json","/oceanParticles","Splashes",toggle(true)},
    {"Ocean","water-effects.json","/oceanParticleAlpha","Splash opacity",slider(.5),"Requires the effects pack."},
    {"Ocean","buoyancy.json","/oceanStickyEntities","Stick to the surface",toggle(false),"Follow waves directly, without inertia."},
    {"Ocean","targeting.json","/oceanAdjustHitbox","Adjust block targeting",toggle(false),"Moves the local targeting ray with the waves."},
    {"Ocean","ocean-detail.json","/oceanTessellation","Ocean tessellation",toggle(true),"Subdivide nearby water for smoother waves."},
    {"Ocean","ocean-detail.json","/oceanTessellationDistance","Tessellation distance (blocks)",integer(64,16,512)},
    {"Ocean","ocean-detail.json","/enhancedSeafoam","Enhanced seafoam",toggle(true),"Brighten daylight whitecaps on Advanced Bliss 3LR. Turn off for Java lighting. Requires the water adapter and effects pack."},
    {"Ocean","ocean-detail.json","/oceanWaveHeightMultiplier","Wave height",slider(1,0,2),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanBaseSpeed","Wave speed",slider(1,0,3),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanHorizontalWaveScale","Horizontal wave scale",slider(1,.1,2),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanWeatherClear","Clear weather",slider(0,0,3),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanWeatherRain","Rain contribution",slider(.75,0,3),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanWeatherThunder","Thunder contribution",slider(.25,0,3),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanFoamAmount","Whitecap amount",slider(.8,0,2),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","ocean-detail.json","/oceanFoamOpacity","Whitecap opacity",slider(.5,0,2),"Requires a tunable Advanced water export. Restart Minecraft to apply."},
    {"Ocean","surface.json","/oceanRipples","Water ripples",toggle(true)},
    {"Ocean","surface.json","/oceanRainPuddleAmount","Rain ripple probability",slider(.5),"Requires weather particles and water ripples."},
    {"Ocean","surface.json","/oceanRainDropParticles","Rain splash particles",toggle(true),"Show droplets when rain strikes water. Independent of rain ripple probability."},
    {"Ocean","surface.json","/rainSplashesPerTick","Rain splash limit",integer(10,0,128),"Maximum water impacts per tick. Lower values reduce rain spray without changing waves, rain streaks or ripples."},

    {"Liquids","liquids.json","/liquidPhysics","Liquid physics",toggle(true),"Simulate droplets locally on the CPU."},
    {"Liquids","liquids.json","/cpuParticleBudget","Live droplet limit",integer(3072,1,liquid::maxCpuDroplets)},
    {"Liquids","liquids.json","/liquidComputeAmount","Particle amount",integer(4,1,256)},
    {"Liquids","liquids.json","/liquidComputeParticleSize","Radius (blocks)",slider(.075,.02,.25,.005)},
    {"Liquids","liquids.json","/liquidComputeViscosity","Viscosity",slider(.08)},
    {"Liquids","liquids.json","/liquidComputeFriction","Friction",slider(.3)},
    {"Liquids","liquids.json","/liquidComputeShrinkTime","Shrink time (s)",slider(1,0,10,.1)},
    {"Liquids","liquids.json","/particleLifetimeLiquids","Lifetime (s)",slider(6,0,100,.1)},
    {"Liquids","liquids.json","/particleLifetimeVarianceLiquids","Lifetime variance (s)",variance},

    {"Cloth","cloth.json","/capePhysics","Cape physics",toggle(true)},
    {"Cloth","cloth.json","/bannerPhysics","Banner physics",toggle(true)},
    {"Cloth","cloth.json","/bannerPhysicsRange","Banner range (blocks)",slider(48,0,512,1)},
    {"Cloth","cloth.json","/clothSmoothShading","Smooth cloth shading",toggle(false)},
    {"Cloth","cloth.json","/leashPhysics","Leash physics",toggle(true)},
    {"Cloth","cloth.json","/leashLength","Leash length (blocks)",slider(3,.1,30,.1)},
    {"Cloth","cloth.json","/fishingRodPhysics","Fishing line physics",toggle(true)},
    {"Cloth","cloth.json","/fishingLineLength","Line length (blocks)",slider(12,.1,30,.1)},
    {"Cloth","physics_cloth_config.json","/smooth","Smooth wearable shading",toggle(false)},
    {"Cloth","physics_cloth_config.json","/forceArmor","Prioritize armor",toggle(false)},
    {"Cloth","physics_cloth_config.json","/range","Wearable range (blocks)",slider(48,0,128,1)},

    {"Projectiles","projectiles.json","/snowball/model","Snowball model",model},
    {"Projectiles","projectiles.json","/snowball/impact","Snowball impact",impact},
    {"Projectiles","projectiles.json","/snowball/shade","Snowball shading",toggle(false)},
    {"Projectiles","projectiles.json","/egg/model","Egg model",model},
    {"Projectiles","projectiles.json","/egg/impact","Egg impact",impact},
    {"Projectiles","projectiles.json","/egg/shade","Egg shading",toggle(false)},
    {"Projectiles","projectiles.json","/enderpearl/model","Ender pearl model",model},
    {"Projectiles","projectiles.json","/enderpearl/impact","Ender pearl impact",impact},
    {"Projectiles","projectiles.json","/enderpearl/shade","Ender pearl shading",toggle(false)},

    {"Snow","snow.json","/snowPhysics","Snow physics",toggle(true)},
    {"Snow","snow-render.json","/renderSnow","Render snow terrain",toggle(true),"Experimental. Turn on to see the simulated surface."},
    {"Snow","snow.json","/snowTracks","Snow tracks",toggle(true)},
    {"Snow","snow.json","/snowTrackEntities","Tracked entities",integer(6,1,60)},
    {"Snow","snow.json","/snowTrackDistance","Track range (blocks)",slider(48,4,240,1)},
    {"Snow","snow.json","/snowQuality","Snow quality",choice("Low (2 samples)\0High (4 samples)\0",1),"Samples per axis. High uses more memory."},
    {"Snow","snow-shapes.json","/snowType","Shape",choice("Round\0Cube\0",1)},
    {"Snow","snow-shapes.json","/snowSmoothShading","Smooth shading",toggle(true)},
    {"Snow","snow-shapes.json","/grassSnowy","Snow on grass",toggle(true)},
    {"Snow","snow-shapes.json","/snowThickness","Thickness",slider(0,0,.5),"Applies to rounded snow with smooth shading."},
    {"Snow","snow-shapes.json","/snowLOD2","Distant detail",slider(4,.01,64,.01),
     "Starts at 4. Reset this tab sets distant detail to 1.",1},

    {"Weather","weather.json","/weatherParticles","Weather particles",toggle(true)},
    {"Weather","surface.json","/nativePrecipitation","Draw weather particles",toggle(true),"Turn off for an external renderer."},
    {"Weather","weather-overlay.json","/replaceStockPrecipitation","Replace Minecraft weather",toggle(true),"Requires the effects pack and weather particles."},
    {"Weather","weather.json","/weatherRainParticleAmount","Rain density",integer(5,0,1000)},
    {"Weather","weather.json","/weatherThunderParticleAmount","Extra storm density",integer(2,0,1000)},
    {"Weather","weather.json","/extraParticlesPerTick","Fallback particles per tick",integer(12,0,128),"Zero disables weather particles."},
    {"Weather","surface.json","/particleRainOpacity","Rain opacity",slider(1)},
    {"Weather","surface.json","/particleSnowOpacity","Snow opacity",slider(1)},
    {"Weather","surface.json","/particleDustOpacity","Dust opacity",slider(1)},
    {"Weather","weather.json","/windPhysics","Wind forces",toggle(true)},
    {"Weather","weather.json","/weatherClearStrength","Base wind",slider(.1,0,100)},
    {"Weather","weather.json","/weatherRainStrength","Rain wind",slider(1,0,100)},
    {"Weather","weather.json","/weatherThunderStrength","Storm wind",slider(1.4,0,100)},

    {"Dynamic blocks","dynamic-blocks.json","/client/vinePhysics","Enable movement",toggle(true),"Simulate plants, chains, lanterns, hanging signs and hinges."},
    {"Dynamic blocks","dynamic-blocks.json","/client/vineRange","Range in blocks",slider(32,20,400,1),"Horizontal distance to the chunk centre."},
    {"Dynamic blocks","dynamic-blocks.json","/client/maxLoadedDynamicBlocks","Active assemblies",integer(20,1,400),"Keep the closest assemblies when the limit is reached."},
    {"Dynamic blocks","dynamic-blocks.json","/client/particleLifetimeVines","Detached lifetime (s)",slider(4,0,100,.1)},
    {"Dynamic blocks","dynamic-blocks.json","/client/particleLifetimeVarianceVines","Lifetime variation (s)",slider(3,0,30,.1)},

    {"Smoke","smoke.json","/smokeMode","Smoke mode",choice("Off\0Pixelated\0Volumetric (CPU)\0",2,1),
        "Requires the effects pack. Stock smoke is retained when replacement is unavailable."},
    {"Smoke","smoke.json","/smokeInNether","Smoke in the Nether",toggle(false)},
    {"Smoke","smoke.json","/smokePhysicsRange","Range (blocks)",slider(100,1,400,1)},
    {"Smoke","smoke.json","/smokeParticleLimit","Particle limit",integer(6000,1,40000),
        "The client caps pixelated smoke at 4,096 particles and volumetric smoke at 6,000."},
    {"Smoke","smoke.json","/smokeDensity","Density",slider(.9,0,2)},
    {"Smoke","smoke.json","/smokeCampfire","Campfire smoke",slider(.3,0,3),"Includes lit soul campfires."},
    {"Smoke","smoke.json","/smokeBlaze","Blaze smoke",slider(0,0,3)},
    {"Smoke","smoke.json","/smokeOther","Other smoke",slider(1,0,3),"Additional smoke events away from identified sources."},

    {"Pixelated","smoke.json","/particleLifetimeSmoke","Smoke lifetime (s)",smokeLifetime,"Choose Pixelated on the Smoke tab. Minimum effective lifetime is 2 seconds."},
    {"Pixelated","smoke.json","/smokeFire","Fire smoke",slider(.3,0,3),"Includes soul fire."},
    {"Pixelated","smoke.json","/particleLifetimeVarianceSmoke","Lifetime variation (s)",smokeLifetimeSpread},
    {"Pixelated","smoke.json","/pixelSmokeDespawnTime","Open air lifetime (s)",openAirTime,"Limits remaining lifetime after smoke reaches open air."},
    {"Pixelated","smoke.json","/pixelSmokeDespawnTimeVariance","Open air variation (s)",openAirSpread},
    {"Pixelated","smoke.json","/smokeColorRed","Light smoke red",lightSmoke},
    {"Pixelated","smoke.json","/smokeColorGreen","Light smoke green",lightSmoke},
    {"Pixelated","smoke.json","/smokeColorBlue","Light smoke blue",lightSmoke},
    {"Pixelated","smoke.json","/smokeDenseColorRed","Dense smoke red",denseSmoke},
    {"Pixelated","smoke.json","/smokeDenseColorGreen","Dense smoke green",denseSmoke},
    {"Pixelated","smoke.json","/smokeDenseColorBlue","Dense smoke blue",denseSmoke},

    {"Volumetric","smoke.json","/smokeVolumeQuality2","Smoke quality",
        choice("Very low\0Low\0Medium\0High\0Very high\0",4,2),"Choose Volumetric on the Smoke tab. Uses a CPU approximation."},
    {"Volumetric","smoke.json","/smokeVolumeBaseScale","Base scale",slider(.85,0,5)},
    {"Volumetric","smoke.json","/smokeVolumeShadow","Self-shadowing",toggle(true)},
    {"Volumetric","smoke.json","/smokeVolumeShadowStrength","Puffiness",slider(.5),"Higher values darken self-shadows. Base scale controls size."},
    {"Volumetric","smoke.json","/smokeVolumeFire","Fire emission chance",slider(.25),"Probability per fire block per 25 ms simulation step."},
    {"Volumetric","smoke.json","/smokeVolumeColorRed","Smoke red",slider(.2,0,2,.005)},
    {"Volumetric","smoke.json","/smokeVolumeColorGreen","Smoke green",slider(.175,0,2,.005)},
    {"Volumetric","smoke.json","/smokeVolumeColorBlue","Smoke blue",slider(.15,0,2,.005)},
    {"Volumetric","smoke.json","/particleLifetimeSmokeVolumetric","Smoke lifetime (s)",smokeLifetime},
    {"Volumetric","smoke.json","/particleLifetimeVarianceSmokeVolumetric","Lifetime variation (s)",smokeLifetimeSpread},
    {"Volumetric","smoke.json","/particleDespawnTimeSmokeVolumetric","Open air lifetime (s)",openAirTime},
    {"Volumetric","smoke.json","/particleDespawnTimeVarianceSmokeVolumetric","Open air variation (s)",openAirSpread},

    {"Fire","fire.json","/fireVfx","Block flames",toggle(true),"Adds flame particles to fire and soul fire with the effects pack."},
    {"Fire","fire.json","/mobFireVfx","Burning actors",toggle(true),"Uses the actor's bounding box."},
    {"Fire","fire.json","/firePhysicsRigidBodiesV2","Burning debris",toggle(true),"Requires block flames and a burning fragment source."},
    {"Fire","fire.json","/fireSmokeParticles","Extra fire smoke",toggle(false),"Adds small smoke puffs when the regular smoke simulation is inactive."},
    {"Fire","fire.json","/fireParticleAmount","Block flame amount",slider(.6,0,4)},
    {"Fire","fire.json","/mobFireParticleAmount","Actor and debris amount",slider(2.4,0,8)},
    {"Fire","fire.json","/fireParticleLimit","Particle limit",integer(100000,1,250000),"The client draws up to 4,096 live fire particles."},
    {"Fire","fire.json","/fireParticleScale","Particle scale",slider(1,.25,4)},
    {"Fire","fire.json","/fireOpacityPower","Opacity power",slider(1,.05,4),"Higher values fade the flame edges faster."},
    {"Fire","fire.json","/fireEmissionPower","Emission",slider(3,0,8),"Affects particle brightness only."},
    {"Fire","fire.json","/smokeEmberParticlesAmount","Volumetric smoke embers",slider(1,0,3),"Additional sparks from fires with volumetric smoke."},

    {"Sounds","wind-audio.json","/windVolume","Wind volume",slider(0,0,2),"Requires the local wind sound pack."},
    {"Sounds","water-effects.json","/localSplashPack","Use local splash sounds",toggle(false),"Enable only with the splash audio pack."},
    {"Sounds","water-effects.json","/oceanSplashVolumeNew","Splash volume",volume},
    {"Sounds","liquids.json","/liquidComputeSoundVolume","Liquid flow volume",volume},
    {"Sounds","block-debris.json","/client/soundVolume","Block impact volume",volume},
};
}
