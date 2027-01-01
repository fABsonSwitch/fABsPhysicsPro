#pragma once
#include "SurfaceApi.h"
#include "SurfaceSettings.h"
#include "Precipitation.h"
#include <vector>

namespace physics_pro {
enum class WeatherHit { None, Solid, Water };

template<class Exposed>
bool crossesWater(Vector p,Vector q,Exposed exposed) {
    if(!(q.y<p.y) || !std::isfinite(p.y-q.y) || p.y-q.y>32. ||
       !finiteSplashVector(p) || !finiteSplashVector(q)) return false;
    constexpr double height=8./9.;
    double const plane=std::floor(p.y-height);
    if(std::abs(plane)>10000000. || std::abs(p.x)>30000001. || std::abs(p.z)>30000001. ||
       std::abs(q.x)>30000001. || std::abs(q.z)>30000001.) return false;
    for(int y=int(plane);y+height>=q.y;--y) {
        double const t=(p.y-y-height)/(p.y-q.y);
        if(exposed(int(std::floor(p.x+t*(q.x-p.x))),y,int(std::floor(p.z+t*(q.z-p.z))))) return true;
    }
    return false;
}

inline bool rippleMotion(Vector velocity, bool airborne, bool spectator) {
    double const speedSquared=velocity.x*velocity.x+velocity.z*velocity.z;
    return !airborne && !spectator && std::isfinite(speedSquared) && speedSquared>0.001;
}

inline FppRippleV1 rainRipple(Vector p, float random) {
    return {p.x,p.y,p.z,-0.22f,0.65f+0.5f*random,0.2f,0.25f,FPP_RAIN_RIPPLE,0};
}
inline FppRippleV1 entryRipple(Vector p, float width) {
    return {p.x,p.y,p.z,-1.f,std::max(1.5f,width*1.2f),0.28f,0.42f,FPP_RADIAL,0};
}
inline FppRippleV1 movementRipple(Vector p, float width, double speed, bool boat) {
    auto const f=float(0.0375 + std::clamp((speed-0.077)/(0.4-0.077),0.,1.)*(0.0625-0.0375));
    auto const radius=boat ? 1.75f : std::max(1.5f,width*1.2f);
    return {p.x,p.y,p.z,-(0.52f+0.12f*f),std::max(radius,f*3.f),
            boat?0.38f:0.28f, boat?0.64f:0.42f, boat?uint32_t(FPP_BOAT_RIPPLE):uint32_t(FPP_RADIAL),0};
}

class WeatherScene {
    struct Particle {
        FppPrecipitationV1 data;
        Vector velocity, lastCollision;
        uint32_t lifetime,seed;
        uint64_t order;
    };
    uintptr_t dimension=0;
    std::vector<Particle> live;
    uint32_t serial{};
    uint64_t order{};
    size_t limit=FPP_MAX_WEATHER_V1;
    std::vector<FppRippleV1> impulses;

    static bool finite(Vector p) {
        return std::abs(p.x)<INT32_MAX/2 && std::abs(p.y)<INT32_MAX/2 && std::abs(p.z)<INT32_MAX/2;
    }
    static bool sameCell(Vector a, Vector b) {
        return std::floor(a.x)==std::floor(b.x) && std::floor(a.y)==std::floor(b.y) &&
               std::floor(a.z)==std::floor(b.z);
    }

public:
    bool begin(uintptr_t id) {
        bool const reset=!id || dimension!=id;
        if(reset) live.clear();
        dimension=id;
        impulses.clear();
        return reset;
    }

    void extended(bool enabled,int maximum=weatherCapacity) {
        limit=enabled ? size_t(std::clamp(maximum,1,weatherCapacity)) : size_t(FPP_MAX_WEATHER_V1);
        if(live.size()>limit) live.resize(limit);
    }
    // Synchronous, simulation-thread read. Renderers must own the rows they publish.
    template<class Visit>
    void forEachParticle(Visit&& visit) const {
        for(auto const& particle:live)visit(particle.data,particle.seed,particle.order);
    }
    void snapshot(std::vector<FppPrecipitationV1>& items,std::vector<uint32_t>& seeds) const {
        items.resize(live.size());
        seeds.resize(live.size());
        for(size_t i=0;i<live.size();++i) {
            items[i]=live[i].data;
            seeds[i]=live[i].seed;
        }
    }
    void clearParticles() { live.clear(); }
    // Sprite tile and roll must not depend on the number of births before a
    // seek. Existing particles keep their original seed for their lifetime.
    void beginReplayBirths(uint32_t first) { serial=first; }
    int liveCount() const { return int(live.size()); }

    template<class Random>
    bool launch(Precipitation kind, Vector p, Vector v, SurfaceConfig const& config, Random&& unit,
                PrecipitationBirth* birth=nullptr) {
        if(!dimension || kind==Precipitation::None || live.size()>=limit ||
           !finite(p) || !finite(v) || !validSurface(config)) return false;
        bool const rain=kind==Precipitation::Rain, dust=kind==Precipitation::Dust;
        uint32_t const life=200u+uint32_t(200*unit());
        uint32_t const shade=dust?uint32_t(255.*(unit()*0.3+0.7)):255u;
        auto const alpha=dust?uint32_t(255.f*config.particleDustOpacity):
            uint32_t(float((rain?175u:155u)+uint32_t(unit()*40.))*
                     (rain?config.particleRainOpacity:config.particleSnowOpacity));
        auto const color=alpha<<24 | shade<<16 | shade<<8 | shade;
        Vector const q{p.x+v.x,p.y+v.y,p.z+v.z};
        live.push_back({{q.x,q.y,q.z,p.x,p.y,p.z,rain?0.23f:0.14f,color,uint32_t(kind),0},v,p,life,++serial*2654435761u,++order});
        if(birth) *birth={live.back().data,v,life};
        return true;
    }

    template<class Clip, class Random, class Splash>
    void advance(Vector eye, SurfaceConfig const& config, bool ocean, Clip&& clip, Random&& unit, Splash&& splash) {
        if(!finite(eye)) {live.clear();return;}
        std::erase_if(live,[&](Particle& item){
            auto& d=item.data;
            if(d.age_ticks++>=item.lifetime) return true;
            bool const rain=d.kind==FPP_RAIN;
            advancePrecipitation(d,item.velocity);
            Vector const p{d.x,d.y,d.z};
            float const x=float(d.x-eye.x), y=float(d.y-eye.y), z=float(d.z-eye.z);
            if(!(x*x+y*y+z*z<=196.f)) return true;
            if (d.age_ticks>1 && sameCell(item.lastCollision,p)) return false;
            auto hit=clip(item.lastCollision,p);
            item.lastCollision=p;
            if (hit==WeatherHit::Water && ocean) {
                if(config.oceanRipples && impulses.size()<FPP_MAX_RIPPLES_V1 && unit()<config.oceanRainPuddleAmount)
                    impulses.push_back(rainRipple(p,unit()));
                if(rain && config.oceanRainDropParticles) splash(p);
            }
            return hit!=WeatherHit::None;
        });
    }

    void entry(Vector p, double verticalSpeed, float width) {
        if(finite(p) && std::isfinite(verticalSpeed) && std::abs(verticalSpeed)>=0.1 &&
           width>0 && std::isfinite(width) && impulses.size()<FPP_MAX_RIPPLES_V1)
            impulses.push_back(entryRipple(p,width));
    }

    void movement(Vector p, Vector prev, Vector velocity, float width, bool boat) {
        if (!finite(p) || !finite(prev) || !finite(velocity) || !std::isfinite(width) || width<=0 ||
            impulses.size()+2>FPP_MAX_RIPPLES_V1) return;
        double const sq=velocity.x*velocity.x+velocity.z*velocity.z;
        if(!rippleMotion(velocity,false,false)) return;
        Vector const mid{0.5*(p.x+prev.x),0.5*(p.y+prev.y),0.5*(p.z+prev.z)};
        impulses.push_back(movementRipple(p,width,std::sqrt(sq),boat));
        impulses.push_back(movementRipple(mid,width,std::sqrt(sq),boat));
    }

    void addImpulse(FppRippleV1 const& e) {
        if(impulses.size()<FPP_MAX_RIPPLES_V1) impulses.push_back(e);
    }
    auto const& ripples() const { return impulses; }

    void collect(FppSurfaceFrameV1& out) const {
        out.particle_count=std::min(uint32_t(live.size()),FPP_MAX_WEATHER_V1);
        out.ripple_count=uint32_t(impulses.size());
        // Keep a representative bounded sample when the renderer has more particles.
        for(size_t i=0;i<out.particle_count;++i)
            out.particles[i]=live[i*live.size()/out.particle_count].data;
        std::copy(impulses.begin(),impulses.end(),out.ripples);
    }
};
void publishSurface(WeatherScene const& scene);
void clearSurface();
}
