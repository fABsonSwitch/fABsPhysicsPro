#pragma once
#include "SplashCollision.h"
#include <algorithm>
#include <array>
#include <numbers>

namespace physics_pro::blast {
enum class Cell { Air, Water, Solid, Unavailable };
inline constexpr int maxLife=41,rayCount=200,maxDrops=2000;
struct RaySummary {int tested{},escaped{},drops{};};
struct Drop { Splash splash; SplashStyle style; };

template<class Unit,class Bounded>
SplashStyle style(float alpha,Unit&& random,Bounded&& integer) {
    // ExplosionOceanSplashParticle first runs its ordinary parent constructor.
    auto result=splashStyle(SplashKind::Regular,alpha,random,integer);
    result.size=.3f+.9f*float(random());
    result.lifetime=25+integer(17);
    result.gravity=.981f;
    result.roll=float(random())*std::numbers::pi_v<float>*2.f;
    return result;
}

template<class Read,class Unit,class Emit>
RaySummary generate(Vector origin,Read&& read,Unit&& random,Emit&& emit) {
    RaySummary stats{};
    if(!finiteSplashVector(origin) || std::abs(origin.x)>30000000. || std::abs(origin.z)>30000000. ||
       std::abs(origin.y)>100000. || read(origin)!=Cell::Water) return stats;
    // ClientboundExplodePacket is mapped to strength 5 by both supplied loaders.
    constexpr int steps=10;
    double const lift=.65+.55*std::sqrt(.5);
    auto jitter=[&](){return (double(random())-.5)*.3;};
    for(int i=0;i<rayCount;++i) {
        Vector d{double(random())-.5,double(random()),double(random())-.5};
        double const length=std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
        if(!(length>0 && std::isfinite(length))) continue;
        d.x/=length;d.y/=length;d.z/=length;
        auto p=origin;
        ++stats.tested;
        for(int k=0;k<steps;++k) {
            p.x+=d.x;p.y+=d.y;p.z+=d.z;
            auto const cell=read(p);
            if(cell==Cell::Water) continue;
            if(cell!=Cell::Air) break;
            ++stats.escaped;
            double const speed=.6+double(k)/steps*(.2-.6);
            for(int j=0;j<10;++j) {
                double const angle=2.*std::numbers::pi*double(random());
                double const radius=.4+.6*std::sqrt(double(random()));
                double const x=radius*std::cos(angle),z=radius*std::sin(angle);
                double const up=(.11+double(random())*.14)*lift;
                Splash drop{{p.x+x*.1+jitter(),p.y+double(random())*.4,p.z+z*.1+jitter()},
                            {x*.1+jitter()+d.x*speed,up+d.y*speed,z*.1+jitter()+d.z*speed}};
                if(!finiteSplashVector(drop.position) || !finiteSplashVector(drop.velocity)) continue;
                emit(drop);
                ++stats.drops;
            }
            break;
        }
    }
    return stats;
}

// A single reservoir can sample multiple simultaneous blasts without always
// showing the first rays emitted. Call style() only for the retained particles.
template<size_t Limit> struct Reservoir {
    static_assert(Limit>0 && Limit<=maxDrops);
    std::array<Splash,Limit> items{};
    int seen=0;
    template<class Integer> void add(Splash const& drop,Integer&& bounded) {
        int const n=++seen;
        int const index=n<=int(Limit) ? n-1 : bounded(n);
        if(index>=0 && index<int(Limit)) items[index]=drop;
    }
    std::span<Splash const> selected() const {return {items.data(),std::min(size_t(seen),Limit)};}
};

struct Path {
    std::array<spray::Point,maxLife+1> offset{};
    int end{},tx{},tz{};
    bool contact{};
};

// Repeat the existing Java particle solver over short windows. Preserve its
// permanent stop latch and velocities across windows, with the explosion-only
// post-move air test after each whole tick. No interpolation across a landing.
template<class Read>
std::optional<Path> forecast(Drop const& drop,std::span<spray::Box const> solids,Read&& read) {
    auto s=drop.style;
    int const life=s.lifetime;
    if(life<1 || life>maxLife || !finiteSplashVector(drop.splash.position) ||
       !finiteSplashVector(drop.splash.velocity)) return {};
    auto part=drop.splash;
    Path out;
    out.end=out.tx=out.tz=life;
    int first=0;
    while(first<life) {
        s.lifetime=std::min(life-first,spray::maxLife);
        auto segment=spray::predict(part,s,solids);
        if(!segment) return {};
        for(int i=1;i<=s.lifetime;++i) {
            int const tick=first+i;
            if(segment->stopX==i) {out.tx=tick;part.velocity.x=0.;out.contact=true;}
            if(segment->stopZ==i) {out.tz=tick;part.velocity.z=0.;out.contact=true;}
            auto& p=out.offset[tick];
            for(int j=0;j<3;++j) p[j]=out.offset[first][j]+segment->position[i][j];
            part.position={drop.splash.position.x+p[0],drop.splash.position.y+p[1],drop.splash.position.z+p[2]};
            part.velocity.y-=.04*s.gravity;
            if(std::abs(segment->position[i][1]-segment->position[i-1][1]-part.velocity.y)>1.e-7)
                out.contact=true;
            part.velocity.x*=SplashStyle::friction;
            part.velocity.y*=SplashStyle::friction;
            part.velocity.z*=SplashStyle::friction;
            auto const cell=read(part.position);
            if(cell==Cell::Unavailable) return {};
            if(segment->ground==i || cell!=Cell::Air || segment->stalled==i) {
                if(segment->ground==i || cell!=Cell::Air) out.end=tick;
                out.tx=std::min(tick,out.tx);out.tz=std::min(tick,out.tz);
                for(int j=tick+1;j<=life;++j) out.offset[j]=p;
                return out;
            }
        }
        first+=s.lifetime;
    }
    return out;
}

template<class Set> void bind(Path const& path,int life,Set&& set) {
    set("variable.fpp_end",.05f*float(path.end));
    if(!path.contact || life<1 || life>maxLife) return;
    set("variable.fpp_ctx",float(path.tx));set("variable.fpp_ctz",float(path.tz));
    set("variable.fpp_cx",float(path.offset[std::clamp(path.tx,0,life)][0]));
    set("variable.fpp_cz",float(path.offset[std::clamp(path.tz,0,life)][2]));
    for(int i=1;i<=maxLife;++i) {
        char name[]="variable.fpp_cy00";
        name[15]=char('0'+(i<10 ? i : i/10));
        name[16]=char(i<10 ? 0 : '0'+i%10);
        set(name,float(path.offset[std::min(i,life)][1]));
    }
}
}
