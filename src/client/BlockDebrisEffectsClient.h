#pragma once
#include "BlockDebrisEffects.h"
#include "client/BlockDebrisAudio.h"
#include "mc/comprehensive/ParticleType.h"
#include "mc/world/level/Level.h"

namespace physics_pro::debris::effects {
inline constexpr ParticleType nativeType(Kind kind) {
    constexpr ParticleType types[]={
        ParticleType::Undefined,ParticleType::Lava,ParticleType::Explode,ParticleType::PortalReverse,
        ParticleType::WaterSplash,ParticleType::Smoke,ParticleType::WhiteSmoke,ParticleType::LargeSmoke,
        ParticleType::Flame,ParticleType::BlueFlame,ParticleType::Bubble,ParticleType::Crit,
        ParticleType::Heart,ParticleType::Portal,ParticleType::DripWater,ParticleType::DripLava,
        ParticleType::DripHoney,ParticleType::VillagerAngry,ParticleType::VillagerHappy,
        ParticleType::EnchantingTable,ParticleType::Note,ParticleType::WitchSpell,ParticleType::EndRod,
        ParticleType::DragonBreath,ParticleType::Spit,ParticleType::Totem,ParticleType::Ink,
        ParticleType::Slime,ParticleType::SnowballPoof,ParticleType::CampfireSmoke,
        ParticleType::CampfireSmokeTall,ParticleType::Soul,ParticleType::Snowflake,ParticleType::SculkSoul,
        ParticleType::CherryLeaves,ParticleType::DustPlume,ParticleType::ElectricSpark,
        ParticleType::SporeBlossomAmbient,ParticleType::MyceliumDust,ParticleType::LargeExplode,
        ParticleType::HugeExplosion
    };
    static_assert(std::size(types)==size_t(Kind::ExplosionEmitter)+1);
    return size_t(kind)<std::size(types)?types[size_t(kind)]:ParticleType::Undefined;
}
struct ClientSink {
    ::Level& level;
    void emit(Sample const& sample) {
        auto const p=sample.point,v=sample.velocity;
        level.addParticle(nativeType(sample.kind),Vec3{float(p.x),float(p.y),float(p.z)},
                          Vec3{float(v.x),float(v.y),float(v.z)},0,nullptr,false);
    }
    bool play(char const* name,sound::Cue const& cue) const {
        return sound::NativeHits{}.play(name,cue);
    }
};
}
