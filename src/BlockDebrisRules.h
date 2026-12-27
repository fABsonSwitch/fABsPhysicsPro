#pragma once
#include "BlockDebris.h"
#include "BlockDebrisEffects.h"
#include <map>
#include <functional>

namespace physics_pro::debris {
enum class Curve {Linear,EaseIn,EaseOut,Bounce,Elastic,InBounce};
enum class Despawn {Shrink,Vanish,ShrinkAndVanish};
struct Animation {
    Curve curve=Curve::Linear;
    float speed=.5f;
    Despawn type=Despawn::Shrink;
};
struct BlockRule {
    Rule rule{};
    int64_t animation=-1;
};
struct Visual {
    float scale=1.f,alpha=1.f;
};
inline float progress(Curve curve,float t) {
    auto bezier=[&](float a,float b) {
        float u=1-t;
        return a*(u*u)*3*t+b*(t*t)*3*u+float(std::pow(double(t),3.));
    };
    switch(curve) {
    case Curve::Linear:return t;
    case Curve::EaseIn:return bezier(.9f,1.f);
    case Curve::EaseOut:return bezier(.06f,.1f);
    case Curve::Bounce:return bezier(0,2);
    case Curve::Elastic:
        return 1.f+float(std::pow(2.,double(-10.f*t)))*float(std::sin(double((10.f*t-.75f)*2.0943952f)));
    case Curve::InBounce: {
        float u=1-t;
        float base=0;
        if(u>=float(2.5/2.75)) {u-=2.625f/2.75f;base=.984375f;}
        else if(u>=2.f/2.75f) {u-=2.25f/2.75f;base=.9375f;}
        else if(u>=1.f/2.75f) {u-=1.5f/2.75f;base=.75f;}
        return 1.f-(7.5625f*u*u+base);
    }
    }
    return t;
}
inline Visual sample(Animation animation,float remaining) {
    if(!(remaining>0.f)) return {0,0};
    if(remaining>animation.speed || !(animation.speed>0.f)) return {};
    auto const amount=progress(animation.curve,remaining/animation.speed);
    return {animation.type==Despawn::Vanish ? 1.f : amount,
            animation.type==Despawn::Shrink ? 1.f : std::min(1.f,amount)};
}
struct RuleBook {
    Settings settings{};
    int64_t mainAnimation=-1;
    std::map<int64_t,Animation> animations;
    std::map<int64_t,std::vector<effects::Row>> effects;
    std::map<std::string,BlockRule,std::less<>> blocks;
    std::map<std::string,std::string,std::less<>> aliases;
    bool stockParticles=false,cracks=true,serverParticles=true;
    float soundVolume=1.f;
    int grabKeyCode=0;
    std::string lookupName(std::string_view key) const {
        std::string name=key.find(':')==std::string_view::npos ? "minecraft:"+std::string(key) : std::string(key);
        if(auto it=aliases.find(name);it!=aliases.end()) return it->second;
        // Preserve native block names for the terrain atlas. Explicit rules
        // and user aliases take precedence over built-in ID translations.
        if(name=="minecraft:brick_block" && !blocks.contains(name)) return "minecraft:bricks";
        return name;
    }
    BlockRule lookup(std::string_view key) const {
        auto i=blocks.find(lookupName(key));
        return i==blocks.end()?BlockRule{}:i->second;
    }
    int64_t animationId(std::string_view key) const {
        int64_t id=lookup(key).animation;
        if(id!=-1 && animations.contains(id)) return id;
        return mainAnimation!=-1 && animations.contains(mainAnimation) ? mainAnimation : -1;
    }
    Animation animation(std::string_view key) const {
        auto id=animationId(key);
        return id==-1 ? Animation{} : animations.at(id);
    }
    Visual visual(std::string_view key,double life) const {return sample(animation(key),float(life));}
    double duration(std::string_view key,double unit) const {
        auto rule=resolve(lookup(key).rule,settings);
        if(rule.mode==Mode::Off || !std::isfinite(unit)) return 0;
        return sampledLife(rule,std::clamp(unit,0.,1.),animation(key).speed);
    }
    void apply(Settings& target) const {
        bool enabled=target.enabled;
        target=settings;
        target.enabled=enabled;
        target.despawn=mainAnimation!=-1 && animations.contains(mainAnimation) ?
            animations.at(mainAnimation).speed : Animation{}.speed;
    }
    void operator()(Break& e) const {
        e.rule=lookup(e.name).rule;
        e.despawn=animation(e.name).speed;
    }
};
}
