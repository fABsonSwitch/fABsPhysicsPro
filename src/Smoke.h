#pragma once
#include "BlockDebrisMesh.h"
#include "VolumetricSmoke.h"
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace physics_pro::smoke {
using debris::Vec;
using debris::Bounds;

struct Settings : volume::Options {
    std::string smokeMode="PIXELATED";
    bool smokeInNether=false;
    int smokeParticleLimit=6000;
    float smokeDensity=.9f,smokePhysicsRange=100.f;
    float smokeFire=.3f,smokeCampfire=.3f,smokeBlaze=0.f,smokeOther=1.f;
    float particleLifetimeSmoke=60.f,particleLifetimeVarianceSmoke=15.f;
    float pixelSmokeDespawnTime=0.f,pixelSmokeDespawnTimeVariance=2.5f;
    float smokeColorRed=.56f,smokeColorGreen=.56f,smokeColorBlue=.56f;
    float smokeDenseColorRed=.364f,smokeDenseColorGreen=.364f,smokeDenseColorBlue=.364f;
    bool valid() const {
        auto in=[](float f,float high){return f>=0 && f<=high;};
        if(smokeMode!="PIXELATED" && smokeMode!="OFF" && smokeMode!="VOLUMETRIC") return false;
        for(auto f:{smokeColorRed,smokeColorGreen,smokeColorBlue,
                    smokeDenseColorRed,smokeDenseColorGreen,smokeDenseColorBlue}) if(!in(f,1)) return false;
        return validVolume() && smokeParticleLimit>=1 && smokeParticleLimit<=40000 && in(smokeDensity,2) &&
            smokePhysicsRange>=1 && smokePhysicsRange<=400 && in(smokeFire,3) && in(smokeCampfire,3) &&
            in(smokeBlaze,3) && in(smokeOther,3) && in(particleLifetimeSmoke,300) &&
            in(particleLifetimeVarianceSmoke,30) && in(pixelSmokeDespawnTime,100) &&
            in(pixelSmokeDespawnTimeVariance,30);
    }
    bool volumetric() const {return smokeMode=="VOLUMETRIC";}
    bool mutesNetherFire(bool nether) const {return nether && !smokeInNether && smokeMode!="OFF";}
    bool runs(bool nether) const {return enabled(nether) || (volumetric() && (!nether || smokeInNether));}
    size_t limit() const {return size_t(std::clamp(smokeParticleLimit,1,volumetric()?6000:4096));}
    bool enabled(bool nether) const {return smokeMode=="PIXELATED" && (!nether || smokeInNether);}
};
enum class Kind { None,Fire,SoulFire,Campfire,SoulCampfire,Blaze,Other,BurningActor,BurningBody };
inline Kind identify(std::string_view name,bool extinguished=false) {
    if(name.starts_with("minecraft:")) name.remove_prefix(10);
    if(name=="fire") return Kind::Fire;
    if(name=="soul_fire") return Kind::SoulFire;
    if(!extinguished && name=="campfire") return Kind::Campfire;
    if(!extinguished && name=="soul_campfire") return Kind::SoulCampfire;
    return Kind::None;
}
inline bool fire(Kind kind) {return kind==Kind::Fire || kind==Kind::SoulFire;}
inline bool insideSmokeSource(Vec point,Vec origin) {
    Vec const offset=point-origin;
    return offset.x>=0 && offset.x<=1 && offset.z>=0 && offset.z<=1 &&
           offset.y>=0 && offset.y<=1.5;
}
inline bool camp(Kind kind) {return kind==Kind::Campfire || kind==Kind::SoulCampfire;}
inline bool valid(Vec v) {
    return std::abs(v.x)<=30000064 && std::abs(v.z)<=30000064 && std::abs(v.y)<65536;
}
struct Source {Kind kind; Vec p; Vec velocity{}; uint64_t emitterId{}; Vec halfExtents{}; bool soul{}; float burnIntensity=1.f; bool burnSmoke{}; uint8_t fireNormal=1;};
inline double fireChance(float amount) {
    return std::min(1.,(2./11.)*std::max(0.f,amount)/.3);
}
inline uint32_t mix(uint32_t n) {
    n^=n>>16;n*=2146121005u;n^=n>>15;n*=2221713035u;n^=n>>16;
    return n;
}
inline float hash(uint32_t n) {return float(mix(n)>>8)*(1.f/16777216.f);}
inline float unit(float value) {return std::clamp(value,0.f,1.f);}
inline float smooth(float v) {v=unit(v);return v*v*(3.f-2.f*v);}
struct Particle {
    Vec old,p,velocity,change,frameStart;
    uint32_t id{};
    float life{},despawn{},age{},phase{},radius{},scale{},damping{},density=1,average=1;
    float radial{},swirl{};
    bool open{};
    void expose() {life=std::min(life,std::max(1.1f,despawn));open=true;}
};
struct Sprite {Vec center,color;float width,alpha,dispersion;unsigned tile;};
inline Sprite appearance(Particle const& p,Settings const& s,double partial) {
    auto const t=std::clamp(partial,0.,1.);
    auto const age=float((p.age+.025*t)/.55);
    auto const life=float(std::max(0.,p.life-.025*t)/.55);
    float const dispersion=smooth(1-life*.5f),expansion=1+1.4f*dispersion;
    float const width=std::max(1.f,std::floor(p.scale*unit(age*1.5f)*expansion*16.f+.5f))/16.f;
    float const fade=life>=2?1.f:1.f-std::exp2(-5.f*life);
    float const opacity=std::min(.85f,smooth(age/.4f)*fade*(.9f+.55f*unit((p.average-1)/6))*
        (.65f+.7f*p.phase)*.42f*(.3f+.7f*smooth(p.scale/1.7f))/(expansion*expansion));
    Vec const light{s.smokeColorRed,s.smokeColorGreen,s.smokeColorBlue};
    Vec const dense{s.smokeDenseColorRed,s.smokeDenseColorGreen,s.smokeDenseColorBlue};
    return {p.old+(p.p-p.old)*t,light+(dense-light)*unit((p.average-1)/19),width,
            unit(opacity*s.smokeDensity),dispersion,(p.id&3u)+4u*unsigned(unit(dispersion)*3.f+.5f)};
}
// Java composites pixel smoke over the finished frame, after a shader pack's
// final pass. Shader packs here blend particles in linear light instead, where
// the same alpha hides far less of a bright sky. Return the alpha that darkens
// the displayed background equally. The factors are the mean coverage of the
// Java mask divided by that of each dispersion row in the bundled atlas.
inline float linearOpacity(float alpha,unsigned tile) {
    constexpr float coverage[]{.696f,.668f,.718f,.899f};
    return 1.f-std::pow(1.f-unit(alpha)*coverage[std::min(tile/4u,3u)],2.2f);
}
// Keep Bedrock's plume when the replacement is thin or has drifted away.
// SmokeHelper claims the call before the fractional spawn roll. A gust or
// a quiet interval between bursts must not re-enable stock campfire puffs.
inline bool ownsCampfire(Kind kind,Vec point,Vec eye,Settings const& settings,bool nether) {
    double const range=settings.smokePhysicsRange;
    return camp(kind) && settings.runs(nether) && settings.smokeCampfire>0 &&
           range>0 && (point-eye).sq()<range*range;
}
inline bool coversSource(Vec block,Vec center,double alpha,double radius) {
    Vec const delta=center-(block+Vec{.5,0,.5});
    return alpha>=.18 && radius>=.09 && delta.y>=.2 && delta.y<=2.6 &&
           delta.x*delta.x+delta.z*delta.z<=.36;
}
inline Vec clamped(Vec p,double extent) {
    for(int i=0;i<3;++i) p[i]=std::clamp(p[i],-extent,extent);
    return p;
}
// The visit callback provides world-space collision boxes intersecting a
// swept cube. Each axis moves independently, without tunneling through slabs.
template<class Visit>
bool displace(Vec& p,double radius,Vec& v,double dt,Visit&& visit) {
    double const longest=std::max({std::abs(v.x),std::abs(v.y),std::abs(v.z)})*dt;
    int const steps=int(std::clamp(std::ceil(longest/std::max(.01,.75*radius)),1.,4.));
    for(int step=0;step<steps;++step) for(int a=0;a<3;++a) {
        auto const distance=v[a]*dt/steps;
        if(distance==0) continue;
        Vec half{radius,radius,radius};
        Bounds sweep{p-half,p+half};
        sweep.min[a]+=std::min(0.,distance);sweep.max[a]+=std::max(0.,distance);
        auto moved=distance;
        if(!visit(sweep,[&](Bounds box){
            for(int k=0;k<3;++k) if(k!=a && (p[k]+radius<=box.min[k] || p[k]-radius>=box.max[k])) return;
            if(distance>0 && p[a]+radius<=box.min[a]+1.e-7)
                moved=std::min(moved,std::max(0.,box.min[a]-p[a]-radius));
            if(distance<0 && p[a]-radius>=box.max[a]-1.e-7)
                moved=std::max(moved,std::min(0.,box.max[a]-p[a]+radius));
        })) return false;
        p[a]+=moved;
        if(std::abs(moved-distance)>1.e-6) v[a]=0;
    }
    return true;
}
inline Vec turbulence(Particle const& p,double simTime,float ramp) {
    uint32_t const a=mix(p.id^0x9e3779b9u),b=mix(a^0x7f4a7c15u);
    auto phase=[](uint32_t n){return (n&1023u)*.006135923151542565;};
    double const rate=.95f*(.65f+.75f*hash(p.id^0x13579bdfu));
    double const t=simTime*.175f;
    auto wave=[&](double coord,double k,double f,uint32_t key){
        double const r=rate*k;
        return std::cos(coord*r+t*f+phase(key))*r;
    };
    Vec change{wave(p.p.y,.89,.91,b>>20)-wave(p.p.z,.93,.97,a>>20),
               wave(p.p.z,1.13,1.21,a>>10)-wave(p.p.x,1.11,1.09,b>>10),
               wave(p.p.x,1.07,1.17,b)-wave(p.p.y,1.,1.,a)};
    double const pulse=.5+.5*std::sin(t*.55+phase(a>>20));
    change=change*((.05f*(.6f+hash(p.id^0x2468ace0u)))*(1.+pulse*pulse*.35f)*(.35f+.65f*ramp));
    change.y+=.35f*(.55f+.45f*ramp)*(.7+.9*unit((p.average-1)/6))*(.75+.5*hash(p.id^0xcafebabeu));
    return change;
}

class Domain {
    struct Cell {int x,y,z;bool operator==(Cell const&) const=default;};
    struct Node {Cell cell;int next;};
    std::vector<int> heads;
    std::vector<Node> nodes;
    std::vector<Particle> items;
    std::vector<Vec> emberEvents;
    uint32_t emberSeed=0x98463a;
    float emberAmount{};
    void ember(Vec position,float chance) {
        if(emberAmount>0 && emberEvents.size()<512 && hash(++emberSeed)<chance*emberAmount)
            emberEvents.push_back(position);
    }
    double accumulator{},simTime{};
    uint32_t serial=13579;
    size_t retirement=0;
    float random() {return hash(++serial);}
    size_t bucket(Cell c) const {
        return (unsigned(c.x)*73856093u ^ unsigned(c.y)*19349663u ^ unsigned(c.z)*83492791u)&(heads.size()-1);
    }
    static Cell cell(Vec p) {
        return {int(std::floor(p.x*2+.5)),int(std::floor(p.y*2+.5)),int(std::floor(p.z*2+.5))};
    }
    void interactions() {
        if(items.size()<2) return;
        size_t slots=64;
        while(slots<items.size()*4) slots*=2;
        heads.assign(slots,-1);nodes.clear();nodes.reserve(items.size());
        unsigned pairs=0;
        for(auto& p:items) {
            auto const center=cell(p.p);
            for(int i=-1;i<=1;++i) for(int j=-1;j<=1;++j) for(int k=-1;k<=1;++k) {
                Cell const c{center.x+i,center.y+j,center.z+k};
                for(int n=heads[bucket(c)];n>=0;n=nodes[n].next) {
                    if(nodes[n].cell!=c) continue;
                    if(++pairs>262144) return;
                    auto& q=items[n];
                    int const dist=i*i+j*j+k*k;
                    float const contribution=dist?float(1.5/std::sqrt(double(dist))):2.f;
                    q.density+=contribution;p.density+=contribution;
                    Vec d=q.p-p.p;
                    double const r2=d.sq();
                    if(r2>=.25) continue;
                    if(r2<=1.e-6) d={0,1,0};else d=d*(1./std::sqrt(r2));
                    auto const f=1.55*(r2<=1.e-6?1.:1.-4.*r2);
                    Vec const spin=Vec{d.z,0,-d.x}*(((q.id^p.id)&1u)?-1.:1.);
                    q.change=q.change+(d*q.radial+spin*q.swirl)*f;
                    p.change=p.change-(d*p.radial+spin*p.swirl)*f;
                }
            }
            auto& head=heads[bucket(center)];
            nodes.push_back({center,head});head=int(nodes.size())-1;
        }
    }
    template<class Scene> bool emit(Vec pos,Scene& scene,float scale=1.f,Vec velocity={}) {
        bool const volumetric=settings.volumetric();
        if((!volumetric && items.size()>=settings.limit()) || !valid(pos)) return false;
        Particle p{};
        p.frameStart=p.old=p.p=pos;
        p.radius=.15f*scale*(.75f+.5f*random());
        if(!volumetric && velocity.valid())
            p.velocity={std::clamp(velocity.x,-3.,3.),std::clamp(velocity.y,-2.,2.),std::clamp(velocity.z,-3.,3.)};
        if(!scene.valid(pos,volumetric?.001:p.radius)) return false;
        p.damping=.015f+.065f*random();
        if(volumetric) {
            p.life=std::max(2.f,settings.particleLifetimeSmokeVolumetric+random()*settings.particleLifetimeVarianceSmokeVolumetric);
            p.despawn=settings.particleDespawnTimeSmokeVolumetric+random()*settings.particleDespawnTimeVarianceSmokeVolumetric;
        } else {
            p.life=.55f*std::max(2.f,settings.particleLifetimeSmoke+random()*settings.particleLifetimeVarianceSmoke);
            p.despawn=.55f*(settings.pixelSmokeDespawnTime+random()*settings.pixelSmokeDespawnTimeVariance);
        }
        p.id=mix(++serial)&0x00ffffffu;
        p.phase=random();
        p.scale=volumetric?1.f:std::max(.25f,1.7f*(.55f+.9f*hash(p.id^5349582u)));
        if(!volumetric && scene.open(pos)) p.expose();
        if(items.size()>=settings.limit()) items[(retirement++)%items.size()]=p;
        else items.push_back(p);
        return true;
    }
    template<class Scene> void step(Vec eye,Scene& scene,bool first) {
        auto const volumetric=settings.volumetric();
        auto const range=settings.smokePhysicsRange;
        std::erase_if(items,[&](Particle& p){
            if(!volumetric || first) p.old=p.p;
            p.age+=.025f;p.life-=.025f;
            if(p.life<=0 || !valid(p.p) || (p.p-eye).sq()>range*range || !scene.valid(p.p,.001)) return true;
            p.average=p.density+(p.average-p.density)*.94f;
            p.density=1;
            if(!p.open && scene.open(p.p)) {
                if(volumetric) {p.life=std::min(p.life,std::max(2.f,p.despawn));p.open=true;}
                else p.expose();
            }
            // Only FIRE-style particles are currently produced by this domain.
            if(volumetric && !p.open) ember(p.p,.05f);
            float const ramp=smooth(p.age/.85f);
            p.radial=.75f*(.12f+.88f*ramp);p.swirl=.22f*(.35f+.65f*ramp);
            p.change=turbulence(p,simTime,ramp);
            return false;
        });
        interactions();
        for(auto& p:items) {
            auto const damping=p.damping*std::clamp(1.15f-.25f*(.6f+.9f*hash(p.id^uint32_t(-1582119980))),.65f,1.15f);
            p.velocity=p.velocity*(1.-damping)+clamped(p.change,2.9f);
            p.velocity.y+=9.81*.005*.7f;
            auto const wind=scene.wind(p.p);
            if(wind.valid()) p.velocity=p.velocity+wind.times({.35,.07,.35});
            auto boxes=[&](auto bounds,auto visit){return scene.visit(bounds,visit);};
            if(!p.velocity.valid() || !(volumetric ? volume::displace(p.p,p.radius,p.velocity,.025,boxes) :
                displace(p.p,p.radius,p.velocity,.025,boxes))) p.life=0;
        }
        std::erase_if(items,[](Particle const& p){return p.life<=0 || !valid(p.p);});
    }
public:
    Settings settings;
    std::span<Particle const> particles() const {return items;}
    std::span<Vec const> embers() const {return emberEvents;}
    void clear() {emberEvents.clear();items.clear();retirement=0;accumulator=simTime=0;}
    // Java interpolates between smoke steps on its physics clock. Bedrock
    // can run two steps before publishing a client tick. Keep both tick
    // endpoints continuous instead of discarding the first step's motion.
    Vec pixelPosition(Particle const& p) const {
        return p.old+(p.p-p.old)*std::clamp(accumulator/.025,0.,1.);
    }
    Particle forRender(Particle const& p) const {
        Particle row=p;
        if(!settings.volumetric()) {
            row.old=p.frameStart;
            row.p=pixelPosition(p);
        }
        return row;
    }
    template<class Scene> unsigned tick(double seconds,Vec eye,bool nether,std::span<Source const> sources,Scene& scene,float emberRate=0) {
        emberAmount=emberRate;
        emberEvents.clear();
        if(!settings.runs(nether) || !valid(eye)) {clear();return 0;}
        if(!(seconds>0 && std::isfinite(seconds))) return 0;
        bool const volumetric=settings.volumetric();
        double const chance=volumetric?settings.smokeVolumeFire:fireChance(settings.smokeFire);
        if(!volumetric) for(auto& p:items) p.frameStart=pixelPosition(p);
        auto const range=settings.smokePhysicsRange*settings.smokePhysicsRange;
        auto candidate=[&](Vec p,float amount){
            if(!valid(p) || (p-eye).sq()>=range) return;
            for(;amount>0 && (volumetric || items.size()<settings.limit());amount-=1)
                if(amount>=1 || random()<amount) emit(p,scene);
        };
        for(auto const& s:sources) {
            if(camp(s.kind)) {
                // The Java injection runs at the head of particleTick, before the vanilla roll.
                candidate(s.p+Vec{.25+.5*random(),.75+.6*random(),.25+.5*random()},settings.smokeCampfire);
            } else if(s.kind==Kind::Blaze) candidate(s.p,settings.smokeBlaze);
            else if(s.kind==Kind::Other) candidate(s.p,settings.smokeOther);
            else if(s.kind==Kind::BurningBody && s.burnSmoke && (s.p-eye).sq()<range) {
                float const scale=.22f*(.2f+.8f*s.burnIntensity);
                emit(s.p+Vec{0,s.halfExtents.y*.35+.06,0},scene,scale,s.velocity*20.);
            }
        }
        accumulator+=seconds*(volumetric?1.:.55);
        for(int n=0;accumulator+1.e-12>=.025 && n<8;++n) {
            accumulator-=.025;simTime+=.005;
            for(auto const& s:sources) {
                if(!fire(s.kind) || !valid(s.p) || (s.p-eye).sq()>=range || random()>=chance) continue;
                auto point=s.p+Vec{.3+.4*random(),.3+.4*random(),.3+.4*random()};
                ember(point,.35f);
                emit(point,scene);
            }
            step(eye,scene,n==0);
        }
        if(accumulator>=.025) accumulator=std::fmod(accumulator,.025);
        return unsigned(items.size());
    }
};
}
