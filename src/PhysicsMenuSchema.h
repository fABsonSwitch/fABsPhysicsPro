#pragma once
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
};
constexpr auto mobType=choice("Ragdoll\0Blocky\0Fractured\0Fractured with blood\0Off\0Breakable\0Breakable with blood\0",6,0,5);
constexpr auto model=choice("Voxel\0Round\0Classic\0",2);
constexpr auto impact=choice("Shatter\0Bounce\0Disappear\0",2,1);
constexpr auto volume=slider(1,0,2);
constexpr auto lifetime=slider(4,0,100,.1);
constexpr auto variance=slider(3,0,30,.1);
constexpr auto blockRange=slider(96,0,512,1);
constexpr auto strength=slider(1,0,4);

inline constexpr Option options[]={
    {"General","debris.json","/sprintingPhysicsParticles","Sprint particles",toggle(true)},
    {"General","debris.json","/blockPhysicsRange","Sprint range (blocks)",blockRange,"Zero disables sprint particles."},
    {"General","item-depths.json","/itemPhysics","Dropped item physics",toggle(true)},
    {"General","item-depths.json","/itemRotationSpeed","Dropped item rotation speed",slider(1,0,2)},
    {"General","block-debris.json","/client/maxPhysicsObjects","Block object limit",integer(10000,0,30000)},
    {"General","block-debris.json","/client/playbackSpeed","Block simulation speed",slider(1,0,4)},
    {"General","block-debris.json","/client/minecraftBlockBreakParticles","Minecraft break particles",toggle(false)},
    {"General","block-debris.json","/client/crackPhysicsParticles","Mining crack particles",toggle(true)},
    {"General","block-debris.json","/client/serverBlockPhysicsParticles","Server block particles",toggle(true)},

    {"Blocks","block-debris.json","/client/blockSettings/Physics Type","Default break effect",
        choice("Fractured\0Blocky\0Particles\0Off\0Crumbled\0",4,0,4),"Individual block rules can override this choice."},
    {"Blocks","block-debris.json","/client/blockPhysicsRange","Activation range (blocks)",blockRange},
    {"Blocks","block-debris.json","/client/blockSettings/Lifetime","Lifetime (s)",lifetime},
    {"Blocks","block-debris.json","/client/blockSettings/Lifetime Variance","Lifetime variance (s)",variance},
    {"Blocks","block-debris.json","/client/blockSettings/Scale","Fragment scale",slider(1,.05,8)},

    {"Mobs","mobs.json","/ragdolls","Mob death physics",toggle(false),"Enables local death effects for supported models."},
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
    {"Ocean","ocean-detail.json","/oceanTessellation","Ocean tessellation",toggle(false),"Subdivide nearby water for smoother waves."},
    {"Ocean","ocean-detail.json","/oceanTessellationDistance","Tessellation distance (blocks)",integer(64,16,512)},
    {"Ocean","surface.json","/oceanRipples","Water ripples",toggle(true)},
    {"Ocean","surface.json","/oceanRainPuddleAmount","Rain ripple probability",slider(.5),"Requires weather particles and water ripples."},
    {"Ocean","surface.json","/oceanRainDropParticles","Rain splash particles",toggle(false)},

    {"Liquids","liquids.json","/liquidPhysics","Liquid physics",toggle(true),"Simulate droplets locally on the CPU."},
    {"Liquids","liquids.json","/cpuParticleBudget","Live droplet limit",integer(3072,1,4096)},
    {"Liquids","liquids.json","/liquidComputeAmount","Particle amount",integer(4,1,256)},
    {"Liquids","liquids.json","/liquidComputeParticleSize","Radius (blocks)",slider(.075,.02,.25,.005)},
    {"Liquids","liquids.json","/liquidComputeViscosity","Viscosity",slider(.08)},
    {"Liquids","liquids.json","/liquidComputeFriction","Friction",slider(.3)},
    {"Liquids","liquids.json","/liquidComputeShrinkTime","Shrink time (s)",slider(1,0,10,.1)},
    {"Liquids","liquids.json","/particleLifetimeLiquids","Lifetime (s)",slider(6,0,100,.1)},
    {"Liquids","liquids.json","/particleLifetimeVarianceLiquids","Lifetime variance (s)",variance},

    {"Cloth","cloth.json","/bannerPhysics","Banner physics",toggle(true)},
    {"Cloth","cloth.json","/bannerPhysicsRange","Banner range (blocks)",slider(48,0,512,1)},
    {"Cloth","cloth.json","/clothSmoothShading","Smooth banner shading",toggle(false)},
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
    {"Snow","snow-render.json","/renderSnow","Render snow terrain",toggle(false),"Experimental. Turn on to see the simulated surface."},
    {"Snow","snow.json","/snowTracks","Snow tracks",toggle(true)},
    {"Snow","snow.json","/snowTrackEntities","Tracked entities",integer(6,1,60)},
    {"Snow","snow.json","/snowTrackDistance","Track range (blocks)",slider(48,4,240,1)},
    {"Snow","snow.json","/snowQuality","Snow quality",choice("Low (2 samples)\0High (4 samples)\0",1),"Samples per axis. High uses more memory."},
    {"Snow","snow-shapes.json","/snowType","Shape",choice("Round\0Cube\0",1)},
    {"Snow","snow-shapes.json","/snowSmoothShading","Smooth shading",toggle(true)},
    {"Snow","snow-shapes.json","/grassSnowy","Snow on grass",toggle(true)},
    {"Snow","snow-shapes.json","/snowThickness","Thickness",slider(0,0,.5),"Applies to rounded snow with smooth shading."},
    {"Snow","snow-shapes.json","/snowLOD2","Distant detail",slider(4,.01,64,.01)},

    {"Weather","weather.json","/weatherParticles","Weather particles",toggle(true)},
    {"Weather","surface.json","/nativePrecipitation","Draw weather particles",toggle(true),"Turn off for an external renderer."},
    {"Weather","weather-overlay.json","/replaceStockPrecipitation","Replace Minecraft weather",toggle(false),"Requires the effects pack and weather particles."},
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

    {"Sounds","wind-audio.json","/windVolume","Wind volume",slider(0,0,2),"Requires the local wind sound pack."},
    {"Sounds","water-effects.json","/localSplashPack","Use local splash sounds",toggle(false),"Enable only with the splash audio pack."},
    {"Sounds","water-effects.json","/oceanSplashVolumeNew","Splash volume",volume},
    {"Sounds","liquids.json","/liquidComputeSoundVolume","Liquid flow volume",volume},
    {"Sounds","block-debris.json","/client/soundVolume","Block impact volume",volume},
};
}
