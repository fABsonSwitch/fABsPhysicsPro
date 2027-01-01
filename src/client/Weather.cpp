#include "client/Effects.h"
#include "ll/api/mod/NativeMod.h"
#include "client/LocalWind.h"
#include "WeatherField.h"
#include "WeatherScene.h"
#include "RainImpacts.h"
#include "WindAudio.h"
#include "WindDomain.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/client/sound/SoundEngine.h"
#include "mc/deps/audio/PlaySoundOptions.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/world/phys/HitResult.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/Weather.h"
#include "mc/world/level/biome/Biome.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"

namespace physics_pro {
namespace {
struct WindSink {
    SoundEngine& engine;
    Vec3 eye;
    std::optional<uint64_t> play(WindCue cue) const {
        auto const id=engine.play(PlaySoundOptions{windEvent,eye, cue.volume, cue.pitch, 0,
            std::nullopt, true, cue.offsetSeconds, SoundPriority::Default});
        if(!id) return {};
        return id;
    }
    void stop(uint64_t handle) const {engine.stop(handle);}
    bool playing(uint64_t handle) const {return engine.isPlayingSound(handle);}
};
WindAudio windAudio;
uintptr_t audioOwner{},loopWorld{};
LocalWind localWind;
void updateWindAudio(uintptr_t world,Vector eye,FppCameraWindV1 const& sample,float volume) {
    if(!(volume>0.f) || !std::isfinite(volume)) {
        stopWindAudio();
        return;
    }
    if(auto client=ll::service::getClientInstance()) {
        auto engine=client->getSoundEngine();
        auto const key=reinterpret_cast<uintptr_t>(&*engine);
        if(loopWorld && loopWorld!=world) stopWindAudio();
        if(audioOwner!=key) {
            audioOwner=key;
            loopWorld=world;
            localWind.reset();
            windAudio={};
        }
        if(localWind.update(client->getOptions(),windCue(sample,volume),sample.tick)) return;
        WindSink sink{*engine,{float(eye.x),float(eye.y),float(eye.z)}};
        windAudio.update(world,sample,volume,sink);
    }
}

bool desert(Biome const& b) {
    std::string_view const name = *b.mHash;
    return name == "desert" || name == "minecraft:desert";
}
bool permitsPrecipitation(Biome const& b) {
    return b.mRain || b.mSnowAccumulation>0.f;
}
ParticleType nativeWeather(Precipitation kind) {
    if (kind == Precipitation::Snow) return ParticleType::Snowflake;
    if (kind == Precipitation::Dust) return ParticleType::DustPlume;
    return ParticleType::DripWater;
}

// Re-query each used effect once per tick so partial packs and reloads fall
// back independently. addParticleEffect has no success return for retrying.
struct WeatherEffects {
    std::array<std::optional<bool>,3> available{};
    HashedString const* lookup(Precipitation kind) {
        static HashedString const names[]{"fabsphysicspro:rain_streak","fabsphysicspro:snow_flake",
                                          "fabsphysicspro:desert_dust"};
        auto const index=size_t(kind)-1;
        if(index>=available.size()) return nullptr;
        auto& known=available[index];
        if(!known) {
            auto client=ll::service::getClientInstance();
            known=client && client->getMinecraftGame_DEPRECATED().getParticleEffectGroup()
                               .getParticleEffectInfo(names[index])!=nullptr;
        }
        return *known ? &names[index] : nullptr;
    }
    static void emit(Level& level,Actor& camera,HashedString const& effect,Vec3 pos,WeatherSprite const& s) {
        if(s.alpha<=0.f) return;
        auto& vars=*camera.mMolangVariables;
        auto set=[&](char const* name,float value) {
            vars.setMolangVariable(HashedString(name),::MolangScriptArg(value));
        };
        set("variable.fpp_wx",s.vx);
        set("variable.fpp_wy",s.vy);
        set("variable.fpp_wz",s.vz);
        set("variable.fpp_wlife",s.life);
        set("variable.fpp_ww",s.width);
        set("variable.fpp_wh",s.height);
        set("variable.fpp_wa",s.alpha);
        set("variable.fpp_wshade",s.shade);
        set("variable.fpp_wu",float(s.atlasU));
        level.addParticleEffect(effect,pos,vars);
    }
};
}

void stopWindAudio() {
    if(!audioOwner) return;
    if(auto client=ll::service::getClientInstance()) {
        auto engine=client->getSoundEngine();
        if(audioOwner==reinterpret_cast<uintptr_t>(&*engine)) {
            WindSink sink{*engine,{}};
            windAudio.reset(sink);
        }
    }
    localWind.reset();
    loopWorld=0;
    audioOwner=0;
    windAudio={};
}

void updateWeatherEffects(Level& level, Actor& camera, Vector eye, ClientEffects const& settings,
                          WeatherBudget& budget, WeatherScene& scene, WindDomain& field, float (*unit)(),bool batched,
                          uint64_t windTick,float (*impactUnit)(),bool preview) {
    auto const& config=settings.weather;
    auto& dimension = camera.getDimension();
    auto const* weather = dimension.mWeather.get();
    if (!weather || !dimension.mHasWeather ||
        !(std::abs(eye.x)<INT32_MAX/2 && std::abs(eye.y)<INT32_MAX/2 && std::abs(eye.z)<INT32_MAX/2)) {
        budget = {};
        scene.clearParticles();
        field.begin(0,0);
        clearWind();
        stopWindAudio();
        return;
    }
    auto& blocks = dimension.getBlockSourceFromMainChunkSource();
    int const top = blocks.getMaxHeight(), bottom = blocks.getMinHeight();
    int const x = int(std::floor(eye.x)), y = int(std::floor(eye.y)), z = int(std::floor(eye.z));
    auto const state=weatherField(config,weather->mRainLevel,weather->mLightningLevel,ThunderInput::Raw);
    if(y<bottom || y>=top || !state || !blocks.hasChunksAt(BlockPos{x,y,z},0,false)) {
        field.begin(0,0);
        clearWind();
        stopWindAudio();
        budget={};
        scene.clearParticles();
        return;
    }
    float const strength=state->strength;
    field.begin(reinterpret_cast<uintptr_t>(&dimension),windTick);
    WeatherColumns columns{x,z};
    auto height=[&](int cx,int cz) {
        return columns.get(cx,cz,[&](int a,int b)->std::optional<int> {
            BlockPos const pos{a,y,b};
            if(!blocks.hasChunksAt(pos,0,false)) return {};
            return int(blocks.getHeightmapPos(pos).y);
        });
    };
    auto const exposure=windExposure(x,y,z,[&](int cx,int cz) {
        return height(cx,cz).value_or(y+6);
    });
    auto const sample=field.camera(x,y,z,exposure,strength);
    publishWind(sample);

    if(!preview)updateWindAudio(reinterpret_cast<uintptr_t>(&dimension),eye,sample,settings.windVolume);
    if(!config.weatherParticles || config.extraParticlesPerTick==0) {scene.clearParticles();budget={};return;}
    WeatherHeights heights{x,z};
    auto topAt=[&](int cx,int cz) {
        BlockPos const p{cx,y,cz};
        return blocks.hasChunksAt(p,0,false) ? int(blocks.getHeightmapPos(p).y) : top;
    };
    // v190b counts each weather particle at tick entry, even on its final tick.
    int const tickPopulation=scene.liveCount();
    RainImpacts impacts(settings.surface.rainSplashesPerTick);
    scene.advance(eye,settings.surface,settings.oceanPhysics,[&](Vector p, Vector q) {
        if(p.y<bottom || q.y<bottom || p.y>=top || q.y>=top) return WeatherHit::Solid;
        if(batched && heights.above(p,q,topAt)) return WeatherHit::None;
        Vec3 const a{float(p.x),float(p.y),float(p.z)}, b{float(q.x),float(q.y),float(q.z)};
        AABB const bounds{{std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)},
                          {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)}};
        if(!blocks.hasChunksAt(bounds,false)) return WeatherHit::Solid;
        auto const hit=blocks.clip(a,b,true,ShapeType::Collision,32,false,false,nullptr,
            [](BlockSource const&, Block const&, bool){return true;},true);
        auto source=[&](BlockPos const& pos) {
            auto water=[](Block const& block) {
                auto const& name=block.getTypeName();
                return (name=="minecraft:water" || name=="water") && block.getData()==0;
            };
            return water(blocks.getBlock(pos)) || water(blocks.getLiquidBlock(pos));
        };
        if(hit.mIsHitLiquid)
            return source(hit.mLiquid) ? WeatherHit::Water : WeatherHit::Solid;
        if(hit) return WeatherHit::Solid;
        // A collision-only ray can pass straight through a non-solid liquid.
        // Sample the exposed source plane at the crossing, including wind drift.
        if(crossesWater(p,q,[&](int x,int y,int z) {
            return y>=bottom && y+1<top && source({x,y,z}) && blocks.getBlock({x,y+1,z}).isAir();
        })) return WeatherHit::Water;
        return WeatherHit::None;
    },impactUnit,[&](Vector p) {
        if(!preview && impacts.take(p.x,p.z))
            level.addParticle(ParticleType::RainSplash,{float(p.x),float(p.y),float(p.z)},Vec3{},0,nullptr,false);
    });
    int const density=state->density;
    if (!density) { budget = {}; return; }
    int const exposed = exposedVolume(x,y,z,[&](int cx, int cz) {
        BlockPos const pos{cx,y,cz};
        auto const solid=height(cx,cz);
        if (!solid || *solid>=y+6) return y+6;
        auto const& biome = blocks.getBiome(pos);
        if (!permitsPrecipitation(biome) && !desert(biome)) return y+6;
        return *solid;
    });
    static_assert(weatherCapacity==performance::weatherMaximum);
    auto const& limits=settings.performanceLimits;
    int const target=batched ? limits.weatherTarget(weatherPopulation(exposed,density))
                             : WeatherBudget::liveTarget(exposed,density,FPP_MAX_WEATHER_V1);
    int left=batched ? limits.weatherBirths(target,tickPopulation)
                     : budget.take(exposed,density,config.extraParticlesPerTick);
    if (!settings.surface.nativePrecipitation) left=std::max(0,std::min(left,target-scene.liveCount()));
    if (!left) return;
    // Limit failed probes so a tiny opening cannot block a frame.
    int const attempts = left*(batched ? 6 : 4);
    WeatherEffects effects;
    SpawnClimate climateColumns{x,z};
    for (int attempt=0; attempt<attempts && left; ++attempt) {
        double const dx = 2.*unit()-1., dy = 2.*unit()-1., dz = 2.*unit()-1.;
        if (dx*dx+dy*dy+dz*dz > 1.) continue;
        int const px=int(std::floor(eye.x+dx*14)), py=int(std::floor(eye.y+dy*14)), pz=int(std::floor(eye.z+dz*14));
        BlockPos const p{px,py,pz};
        if(py<bottom || py>=top) continue;
        int const motionHeight=std::max(bottom,heights.top(px,pz,topAt));
        if(py<motionHeight || !blocks.canSeeSky(p) || !blocks.getBlock(p).isAir()) continue;
        auto const kind=climateColumns.get(px,pz,py,motionHeight,[&](bool& reusable) {
            auto const& biome=blocks.getBiome(BlockPos{px,y,pz});
            return precipitationAt(desert(biome),permitsPrecipitation(biome),py,motionHeight,[&](int base) {
                auto const temperature=biome.getTemperature(blocks,BlockPos{px,base,pz});
                if(std::isfinite(temperature)) return temperature>=0.15f;
                // The fallback uses the candidate's actual Y, even for the same base.
                reusable=false;
                return weather->isRainingAt(blocks,p);
            });
        });
        if (kind == Precipitation::None) continue;
        Vector const wind=field.direction(px,py,pz);
        auto const v = launchWeather(kind,wind,strength,unit);
        Vec3 const pos{float(px)+unit(),float(py)+unit(),float(pz)+unit()};
        auto const* effect=!batched && settings.surface.nativePrecipitation ? effects.lookup(kind) : nullptr;
        PrecipitationBirth birth{};
        bool const launched=scene.liveCount()<target &&
            scene.launch(kind,{pos.x,pos.y,pos.z},v,settings.surface,unit,effect ? &birth : nullptr);
        if(effect) {
            if(launched) effects.emit(level,camera,*effect,pos,weatherSprite(birth,eye,unit()));
        } else if(!batched && settings.surface.nativePrecipitation) {
            level.addParticle(nativeWeather(kind), pos, Vec3{float(v.x),float(v.y),float(v.z)}, 0, nullptr, false);
        }
        --left;
    }
}
}
