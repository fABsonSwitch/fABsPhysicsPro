#pragma once
#include "RagdollDynamics.h"
#include <limits>

namespace physics_pro::ragdoll::policy {
enum class AnimationType : uint8_t {Shrink=0,Vanish=1,ShrinkAndVanish=2};
struct Animation {
    float speed=.5f; // seconds in the final animation, not a rate
    AnimationType type=AnimationType::Shrink;
    bool valid() const {
        return speed>=0.f && std::isfinite(speed) && unsigned(type)<=2;
    }
};
struct Appearance {
    float scale{},alpha{};
    // Particle colors use byte alpha. Skip quantized zero and vanishing
    // geometry before building an unstable zero-area orientation.
    bool drawable() const {return scale>=.00001f && alpha>=.5f/255.f;}
};
struct Resolved {Settings settings;Animation animation;};
struct MobRule {
    unsigned type=5; // Java MAIN_RULE
    double lifetime=100.,variance=30.;
    std::optional<Animation> animation;
};

// Non-ragdoll modes are deliberately left to their own death paths.
inline std::optional<Resolved> resolve(bool enabled,Resolved main,MobRule const& mob={}) {
    if(!enabled) return {};
    if(mob.type!=5) {
        if(mob.type!=0 && mob.type!=6 && mob.type!=7) return {};
        main.settings.mode=Mode(mob.type);
    }
    if(mob.lifetime!=100.) main.settings.lifetime=mob.lifetime;
    if(mob.variance!=30.) main.settings.variance=mob.variance;
    if(mob.animation) main.animation=*mob.animation;
    if(!main.settings.valid() || !main.animation.valid()) return {};
    return main;
}

// Add this origin once to already posed actor-relative vertices/centers.
// Leave poseTranslation zero if the capture has already baked it in.
inline std::optional<Vec> origin(Vec previous,Vec current,float partial,Vec poseTranslation={}) {
    if(!(partial>=0.f && partial<=1.f) || !previous.valid() || !current.valid()) return {};
    auto result=previous+(current-previous)*double(partial)+poseTranslation;
    if(!result.valid()) return {};
    return result;
}

// ClientLevel.getNearestPlayer(...,8,false) excludes spectators, not creative.
// The radial test uses all three axes. The push direction replaces Y with 2.
inline std::optional<Vec> launchVelocity(Vec mob,Vec deltaPerTick,std::optional<Vec> nearestNonSpectator={}) {
    if(!mob.valid() || !deltaPerTick.valid()) return {};
    Vec result=deltaPerTick*10.;
    if(nearestNonSpectator) {
        if(!nearestNonSpectator->valid()) return {};
        auto sep=mob-*nearestNonSpectator;
        if(sep.sq()<64.) {
            sep.y=2.;
            result=result+sep.unit()*5.;
        }
    }
    if(!narrowed(result).valid()) return {};
    return result;
}

// One unit float per random component. A quiet launch keeps existing seed
// velocities. No random numbers are consumed for visual/fixed attachments.
template<class UnitFloat>
bool applyLaunch(Rig const& rig,std::span<Seed> seeds,Vec velocity,UnitFloat&& unit) {
    if(seeds.empty() || seeds.size()>partCap || rig.bodies.empty() ||
       seeds.size()!=rig.bodies.size()+rig.attachments.size() || !narrowed(velocity).valid()) return false;
    std::array<bool,partCap> seen{};
    for(auto i:rig.bodies) {
        if(i>=seeds.size() || seen[i]) return false;
        seen[i]=true;
    }
    if(velocity.sq()<=.01) return true;
    std::array<Vec,partCap> spin;
    for(auto i:rig.bodies) {
        auto sample=launch(velocity,{double(unit()),double(unit()),double(unit())});
        if(!sample) return false;
        spin[i]=sample->angular;
    }
    for(auto i:rig.bodies) {seeds[i].velocity=narrowed(velocity);seeds[i].angular=spin[i];}
    return true;
}

inline float startDespawn(float remaining,Animation animation={}) {
    return std::isfinite(remaining) && animation.valid()?std::min(remaining,animation.speed):0.f;
}
inline float tick(float remaining,double simulatedSeconds) {
    if(!std::isfinite(remaining) || !std::isfinite(simulatedSeconds) || simulatedSeconds<0.) return remaining;
    return float(double(remaining)-simulatedSeconds);
}
inline bool despawning(float remaining,Animation animation={}) {return remaining<=animation.speed;}
inline bool expired(float remaining) {return remaining<0.f;}

// Curves consume the remaining fraction, not elapsed progress. Java permits
// overshoot for custom scale curves but clamps alpha at the top.
template<class Curve> Appearance appearance(float remaining,Animation animation,Curve&& curve) {
    if(!animation.valid() || !std::isfinite(remaining)) return {};
    float const value=remaining>animation.speed?1.f:remaining<=0.f?0.f:float(curve(remaining/animation.speed));
    if(!std::isfinite(value)) return {};
    return {animation.type==AnimationType::Vanish?1.f:value,
            animation.type==AnimationType::Shrink?1.f:std::min(1.f,value)};
}
inline Appearance appearance(float remaining,Animation animation={}) {
    return appearance(remaining,animation,[](float value){return value;});
}

// roll12 is a bounded integer in [0,12), sampled once per broken link.
inline unsigned breakCount(Settings const& settings,unsigned roll12) {
    if(settings.mode!=Mode::BreakableBlood || !(settings.jointBlood>0.f) ||
       !std::isfinite(settings.jointBlood) || roll12>=12) return 0;
    float const amount=float(8+roll12)*settings.jointBlood;
    constexpr int high=std::numeric_limits<int>::max();
    return amount>=float(high)?unsigned(high):unsigned(amount);
}
} // namespace physics_pro::ragdoll::policy
