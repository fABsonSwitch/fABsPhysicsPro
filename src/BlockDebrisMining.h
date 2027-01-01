#pragma once
#include "BlockDebrisRules.h"

namespace physics_pro::debris::mining {
enum class Face : unsigned {Down,Up,North,South,West,East};
struct Timing {double lifetime=.1,variance=3.;};
inline constexpr Timing crackTiming{.5,.2};
struct Packet {
    Vec position,spread,maxSpeed;
    int count{};
};

// Decision only. A Bedrock particle observer cannot cancel level events
// or remove a combined sound/particles event without side effects.
inline bool suppressBreak(RuleBook const& rules,std::string_view name,bool air) {
    return !rules.stockParticles || (!air && resolve(rules.lookup(name).rule,rules.settings).mode==Mode::Particles);
}
inline bool visible(Vec eye,Vec origin,double range) {
    // MixinClientLevel and MixinClientPacketListener use a strict range test
    // even when the regular destruction path allows unlimited range.
    return eye.valid() && origin.valid() && std::isfinite(range) && range>0 &&
           (origin-eye).sq()<range*range;
}
inline bool untinted(std::string_view name) {
    if(name.starts_with("minecraft:")) name.remove_prefix(10);
    return name=="cauldron" || name=="grass_block";
}

inline std::optional<Body> chip(Break const& tile,Vec position,float side,Random& rng,Timing timing) {
    if(tile.name.empty() || !position.valid() || !std::isfinite(timing.lifetime) ||
       !std::isfinite(timing.variance) || timing.lifetime<0 || timing.variance<0) return {};
    Body b{};
    b.name=tile.name;b.data=tile.data;
    b.origin=tile.origin;
    b.mode=Mode::Particles;
    b.position=b.previous=position;
    b.size={side,side,side};
    b.shape=b.collision=mesh::cube();
    b.despawn=.5;
    b.life=b.duration=float(std::max(b.despawn,timing.lifetime+rng.unit()*timing.variance));
    if(!std::isfinite(b.life)) return {};
    b.u=(float(rng.unit())*3.f)/4.f;
    b.v=(float(rng.unit())*3.f)/4.f;
    b.uvSize=.25;
    return b;
}

inline std::optional<Body> crack(Break const& tile,Face face,Vec eye,RuleBook const& rules,
                                  Random& rng,Timing timing=crackTiming) {
    if(!rules.settings.enabled || !rules.cracks || unsigned(face)>5 || !tile.model.valid() ||
       !visible(eye,tile.block,rules.settings.range)) return {};
    constexpr int axes[]{1,1,2,2,0,0};
    int const axis=axes[unsigned(face)];
    bool const high=unsigned(face)%2==1;
    constexpr float gap=.1f;
    Vec p;
    auto const span=tile.model.size();
    for(int i=0;i<3;++i)
        p[i]=tile.block[i]+rng.unit()*(span[i]-2.f*gap)+gap+tile.model.min[i];
    p[axis]=high?tile.block[axis]+tile.model.max[axis]+gap:tile.block[axis]+tile.model.min[axis]-gap;
    auto const side=float(rng.unit())*.03f+.025f;
    auto b=chip(tile,p,side,rng,timing);
    if(!b) return {};
    Vec direction;
    for(int i=0;i<3;++i) {
        float const normal=i==axis?(high?.3f:-.3f):0.f;
        direction[i]=normal+(float(rng.unit())-.5f)*.3f;
    }
    auto const x=float(direction.x),y=float(direction.y),z=float(direction.z);
    float const multiplier=1.f/float(std::sqrt(double(x*x+y*y+z*z)));
    b->velocity={x*multiplier*2.f,y*multiplier*2.f,z*multiplier*2.f};
    return b;
}

// Java ClientboundLevelParticlesPacket for BlockParticleOption. The caller
// supplies gaussian draws and a body budget. No Bedrock packet is presumed
// to share that layout. Return the number accepted by the caller.
template<class Gaussian,class Accept>
size_t server(Break const& tile,Packet const& packet,Vec eye,RuleBook const& rules,Random& rng,
              size_t budget,Gaussian&& gaussian,Accept&& accept,Timing timing=crackTiming) {
    if(!rules.settings.enabled || !rules.serverParticles || packet.count<0 ||
       !visible(eye,packet.position,rules.settings.range) ||
       !packet.spread.valid() || !packet.maxSpeed.valid()) return 0;
    auto const count=std::min({budget,size_t(std::max(1,packet.count/3)),size_t(rules.settings.maxObjects)});
    auto jitter=[&] {return double(float(rng.unit())*.1f);};
    size_t accepted=0;
    for(size_t n=0;n<count;++n) {
        Vec p,v;
        for(int i=0;i<3;++i) {
            auto const spread=float(packet.spread[i]);
            p[i]=packet.count ? packet.position[i]+(gaussian()*spread+jitter()-.05f)
                              : packet.position[i]+jitter()-.05f;
        }
        for(int i=0;i<3;++i) {
            auto const top=float(packet.maxSpeed[i]);
            float const speed=packet.count?float(gaussian()*top):top*float(packet.spread[i]);
            v[i]=speed*2.f;
        }
        if(!v.valid()) break;
        auto side=float(rng.unit())*.03f+.04f;
        auto b=chip(tile,p,side,rng,timing);
        if(!b) break;
        b->velocity=v;
        b->angular={float(rng.unit())*4.f,float(rng.unit())*4.f,float(rng.unit())*4.f};
        if(!accept(std::move(*b))) break;
        ++accepted;
    }
    return accepted;
}
}
