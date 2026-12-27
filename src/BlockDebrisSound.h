#pragma once
#include "BlockDebrisMesh.h"
#include <optional>
#include <span>
#include <string_view>

namespace physics_pro::debris::sound {
// The solver must report the first crossing of this force threshold.
// Contact point impulses are compared by squared magnitude separately.
constexpr float threshold=.25f;
constexpr uint64_t cooldownNs=500000000;
struct Point {Vec impulse,position;};
struct Material {
    uint64_t key{};
    float volume=1.f;
    bool hit=true;
};
// Java 26.4's sound set gain is separate from the native event's gain.
// Preserve ordinary pack lookups for custom namespaces.
constexpr Material blockMaterial(uint64_t key,std::string_view id) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(id=="anvil" || id=="chipped_anvil" || id=="damaged_anvil" || id=="bell")
        return {key,.3f,true};
    if(id=="cactus_flower" || id=="dried_ghast" || id=="red_shrub" ||
       id=="resin_clump" || id=="resin_block" || id=="shelf_mushroom")
        return {key,1.f,false};
    return {key};
}
struct Source {
    std::optional<Material> sound;
    uint64_t last{};
};
struct Cue {
    Vec position;
    uint64_t key;
    float volume,pitch;
};
// ClientLevel.playLocalSound(..., distanceDelay=true) uses the camera
// distance at emission, then counts ticks on the client sound engine.
inline std::optional<unsigned> delayTicks(Vec position,Vec camera) {
    double const squared=(position-camera).sq();
    if(!std::isfinite(squared)) return {};
    if(squared<=100.) return 0u;
    double const ticks=std::sqrt(squared)/40.*20.;
    return ticks>=2147483647. ? 2147483647u : unsigned(ticks);
}
inline double impulseSquared(Vec impulse) {
    float const x=float(impulse.x),y=float(impulse.y),z=float(impulse.z);
    return x*x+y*y+z*z;
}

class Contacts {
    unsigned ticks{},period=1;
    bool played=false;
public:
    explicit Contacts(bool soundPhysicsRemastered=false):period(soundPhysicsRemastered?20u:1u) {}
    // Call once AFTER processing all contacts in a fixed step.
    void finishStep() {
        if(++ticks>=period) {ticks=0;played=false;}
    }
    std::optional<Cue> contact(bool thresholdFound,std::span<Point const> points,Source* a,Source* b,
                               uint64_t now,float impactVolume,float randomUnit,Vec offset={}) {
        if(played || !thresholdFound || !std::isfinite(impactVolume) || impactVolume<.01f ||
           !(randomUnit>=0 && randomUnit<1)) return {};
        double strongest=0;
        Point const* chosen=nullptr;
        for(auto const& point:points.first(std::min<size_t>(64,points.size()))) {
            double const squared=impulseSquared(point.impulse);
            if(std::isfinite(squared) && squared>strongest) {strongest=squared;chosen=&point;}
        }
        auto const intensity=std::clamp((strongest-.00002)/(.0015-.00002),0.,1.)*impactVolume;
        if(!chosen || !(intensity>0) || !std::isfinite(intensity)) return {};
        std::optional<Material> selected;
        for(auto* body:{a,b}) {
            if(!body || now<=body->last || now-body->last<=cooldownNs) continue;
            if(!selected) selected=body->sound;
            body->last=now;
        }
        if(!selected || !selected->hit) return {};
        float const raw=float(intensity)*(selected->volume+1.f)/8.f;
        if(!(raw>0) || !std::isfinite(raw)) return {};
        Vec const p=offset+Vec{float(chosen->position.x),float(chosen->position.y),float(chosen->position.z)};
        if(!std::isfinite(float(p.x)) || !std::isfinite(float(p.y)) || !std::isfinite(float(p.z))) return {};
        played=true;
        return Cue{p,selected->key,std::min(1.f,raw),.85f+randomUnit*.3f};
    }
};
}
