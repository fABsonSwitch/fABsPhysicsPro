#pragma once
#include "Smoke.h"
#include <map>
#include <numeric>

namespace physics_pro::flames {
using debris::Vec;
using smoke::Source;
using smoke::Kind;

struct Settings {
    bool fireVfx=true,mobFireVfx=true,fireSmokeParticles=false,firePhysicsRigidBodiesV2=true;
    int fireParticleLimit=100000;
    float fireParticleAmount=.6f,mobFireParticleAmount=2.4f,fireParticleScale=1.f;
    float fireOpacityPower=1.f,fireEmissionPower=3.f,smokeEmberParticlesAmount=1.f;
    bool valid() const {
        return fireParticleLimit>=1 && fireParticleLimit<=250000 &&
            fireParticleAmount>=0 && fireParticleAmount<=4 && mobFireParticleAmount>=0 && mobFireParticleAmount<=8 &&
            fireParticleScale>=.25f && fireParticleScale<=4 && fireOpacityPower>=.05f && fireOpacityPower<=4 &&
            fireEmissionPower>=0 && fireEmissionPower<=8 && smokeEmberParticlesAmount>=0 && smokeEmberParticlesAmount<=3;
    }
    size_t limit() const {return size_t(std::clamp(fireParticleLimit,1,4096));}
    bool burnsBodies() const {return fireVfx && firePhysicsRigidBodiesV2;}
    bool enabled() const {return fireVfx || mobFireVfx || smokeEmberParticlesAmount>0;}
};

enum class Type : uint8_t { Flame,Long,Spark,Slow,Ember,Puff };
inline bool flame(Type t) {return t==Type::Flame || t==Type::Long;}
inline float random(uint32_t seed,uint32_t lane) {
    uint32_t n=seed*1664525u+lane*1013904223u;
    n^=n>>16;
    return float(n*2246822519u+3266489917u)/4294967296.f;
}
inline double smooth(double n) {
    n=std::clamp(n,0.,1.);
    return n*n*(3-2*n);
}
inline double opacity(Type t,double ratio,bool actor) {
    if(t==Type::Ember) return 1.;
    if(t==Type::Puff) return smooth(ratio*8.)*smooth((1-ratio)*3.);
    double const enter=(flame(t)?.30:.12)/(actor?3.77:1.);
    double const exit=(flame(t)?.70:.32)/(actor?3.55:1.);
    return (flame(t)?.9899:1.)*std::min(smooth(ratio/enter),smooth((1.-ratio)/exit));
}

// Direction ordinals from v190b. Normals point into the fire cell.
inline constexpr Vec normals[]={{0,-1,0},{0,1,0},{0,0,-1},{0,0,1},{-1,0,0},{1,0,0}};
template<class Flammable,class Emit>
void faces(Source source,bool supported,Flammable const& flammable,Emit const& submit) {
    bool attached=false;
    if(source.kind==Kind::Fire && !supported) {
        for(uint8_t direction=1;direction<6;++direction) {
            if(!flammable(source.p+normals[direction]))continue;
            source.fireNormal=uint8_t(direction^1);
            submit(source);
            attached=true;
        }
    }
    if(!attached)submit(source);
}
inline Vec spawnPoint(Source const& source,double u,double v,double offset) {
    if(source.fireNormal==1 || source.fireNormal>=6)return source.p+Vec{u,.03+offset,v};
    auto const n=normals[source.fireNormal];
    auto p=source.p+Vec{.5,.5,.5}+n*(offset+(n.y?.26:.18)-.48);
    if(n.x)return p+Vec{0,u-.5,v-.5};
    if(n.z)return p+Vec{u-.5,v-.5,0};
    return p+Vec{u-.5,0,v-.5};
}
struct Key {
    Kind kind;
    uint64_t id;
    int x,y,z;
    uint8_t normal=1;
    auto operator<=>(Key const&) const=default;
};
struct Particle {
    Key owner{};
    Vec old,p,v,rise,outward;
    Type type{};
    uint32_t seed{};
    float speed{},width{},height{},phase{},noise{},fuel{},life{},age{},priorAge{};
    bool soul{},actor{},occluded{};
    double convPhase{};
};
struct Emitter {
    std::array<float,4> carry{};
    std::array<unsigned,4> count{};
    float fuel=.8f,coverage=1.f;
    unsigned last{};
    uint32_t next{}; // round robin over the cubes of a mob
};
inline Key key(Source const& s,uint64_t id) {
    if(id) return {s.kind,id,0,0,0};
    return {s.kind,0,int(std::floor(s.p.x)),int(std::floor(s.p.y)),int(std::floor(s.p.z)),s.fireNormal};
}
inline Vec halfSize(Source const& s) {
    Vec h=s.halfExtents;
    if(h.valid() && h.x>0 && h.y>0 && h.z>0 && h.sq()<256.) return h;
    return {.3,.8,.3};
}
// One model cube of a burning mob in world space. The axes are half the
// length of each edge, so they carry both rotation and size.
struct Part {
    Vec center,x,y,z;
    double limb{}; // half edges of the whole limb when this is only a piece of it
    bool valid() const {
        return smoke::valid(center) && x.valid() && y.valid() && z.valid() &&
            x.sq()>0 && y.sq()>0 && z.sq()>0 && x.sq()+y.sq()+z.sq()<256.;
    }
    double extent() const {return std::sqrt(x.sq())+std::sqrt(y.sq())+std::sqrt(z.sq());}
};
struct Body {
    uint64_t emitter{}; // Source::emitterId of the BurningActor
    std::vector<Part> parts; // every visible cube, at most 128
    // Pieces per limb, in the order of the parts. Empty when each is its own.
    std::vector<uint8_t> limbs{};
    bool grouped() const {
        size_t sum=0;
        for(auto n:limbs) {if(!n) return false;sum+=n;}
        return sum && sum==parts.size();
    }
};
// Choose among the pieces of one limb by their surface.
inline size_t piece(std::span<Part const> pieces,double unit) {
    auto area=[](Part const& p) {
        double const a=std::sqrt(p.x.sq()),b=std::sqrt(p.y.sq()),c=std::sqrt(p.z.sq());
        return p.valid()?b*c+a*c+a*b:0.;
    };
    double total=0;
    for(auto const& p:pieces) total+=area(p);
    double left=unit*total;
    for(size_t i=0;i+1<pieces.size();++i) if((left-=area(pieces[i]))<0) return i;
    return pieces.size()-1;
}
struct PartPoint {Vec p,normal;};
// Pick a side by its area, then a point on it.
inline PartPoint partPoint(Part const& part,uint32_t seed,double offset) {
    double const a=std::sqrt(part.x.sq()),b=std::sqrt(part.y.sq()),c=std::sqrt(part.z.sq());
    double const pick=random(seed,1)*(b*c+a*c+a*b);
    double const u=random(seed,3)*2.-1.,v=random(seed,4)*2.-1.,sign=random(seed,2)<.5f?-1.:1.;
    bool const first=pick<b*c,second=!first && pick<b*c+a*c;
    Vec const n=(first?part.x:second?part.y:part.z)*sign;
    Vec const across=first?part.y:part.x,along=first||second?part.z:part.y;
    auto const normal=n.unit();
    return {part.center+n+across*u+along*v+normal*offset,normal};
}
inline Vec convection(double time,double q) {
    return {.2*std::sin(time*.78+q)+.1*std::sin(time*.31+q*1.77),0,
            .2*std::sin(time*.69+q*1.37)+.1*std::sin(time*.27+q*.63)};
}

inline Vec emberCurl(Particle const& p,double ticks) {
    auto const a=smoke::mix(p.seed^0x9e3779b9u),b=smoke::mix(a^0x7f4a7c15u);
    auto phase=[](uint32_t q){return (q&1023u)*.006135923151542565;};
    double const rate=1.1*(.75+.6*smoke::hash(p.seed^0x13579bdfu));
    double const t=(ticks+p.age*20.)*.06;
    auto wave=[&](double x,double factor,double f,uint32_t q) {
        double const k=rate*factor;
        return std::cos(x*k+t*f+phase(q))*k;
    };
    Vec curl{wave(p.p.y,.89,.91,b>>20)-wave(p.p.z,.93,.97,a>>20),
             .45*(wave(p.p.z,1.13,1.21,a>>10)-wave(p.p.x,1.11,1.09,b>>10)),
             wave(p.p.x,1.07,1.17,b)-wave(p.p.y,1.,1.,a)};
    double const pulse=.5+.5*std::sin(t*.55+phase(a>>20));
    return curl*(.00825*(.7+.8*smoke::hash(p.seed^0x2468ace0u))*(1.+pulse*pulse*.22)*smooth(p.age/.15));
}

inline void advance(Particle& p,double dt,double time,bool ceiling) {
    if(flame(p.type)) {
        double const pulse=std::sin(time*1.05+p.phase*.61);
        auto goal=(ceiling?p.outward:p.rise)*p.speed;
        goal.y*=1.+.1*pulse;
        if(!p.actor) goal=goal+convection(time,p.convPhase)*(.42+.12*pulse);
        p.v=p.v+(goal-p.v)*(1.-std::exp(-5.5*dt));
    } else {
        bool const slow=p.type==Type::Slow;
        double const f=time*(slow?2.8:6.8)+p.phase;
        Vec const change{std::sin(f*1.17+p.noise*23)+.45*std::cos(f*2.03+p.noise*11),
                         slow?.06:.2+.12*std::sin(f*1.43+p.noise*7),
                         std::cos(f*.93+p.noise*17)+.45*std::sin(f*1.71+p.noise*29)};
        p.v=(p.v+change*((slow?.55:1.85)*dt))*std::exp((slow?-.55:-.3)*dt);
    }
    p.p=p.p+p.v*dt;
}

struct Cell {
    int x,y,z;
    auto operator<=>(Cell const&) const=default;
};
// Java never meshes stock fire while block flames are on. Here the model sits
// in a cached terrain mesh and only discovered fires have a replacement. Hide
// a block after its flames have drawn steadily, and restore it when they stop.
// touch reports cells whose section needs a new mesh.
class StockGate {
    struct State {unsigned good{},bad{};bool hidden{},covered{};};
    std::map<Cell,State> cells;
public:
    static constexpr unsigned confirm=10,grace=40;
    template<class Touch> bool update(std::span<Cell const> covered,bool drawing,Touch&& touch) {
        bool changed=false;
        for(auto& pair:cells) pair.second.covered=false;
        if(drawing) for(auto const& cell:covered) cells[cell].covered=true;
        for(auto it=cells.begin();it!=cells.end();) {
            auto& s=it->second;
            if(s.covered) {
                s.bad=0;
                if(!s.hidden && ++s.good>=confirm) {s.hidden=changed=true;touch(it->first);}
            } else {
                s.good=0;
                if(!s.hidden || ++s.bad>=grace) {
                    if(s.hidden) {changed=true;touch(it->first);}
                    it=cells.erase(it);
                    continue;
                }
            }
            ++it;
        }
        return changed;
    }
    template<class Touch> void release(Touch&& touch) {
        for(auto const& [cell,s]:cells) if(s.hidden) touch(cell);
        cells.clear();
    }
    // Sorted for lookup from terrain workers.
    std::vector<Cell> hidden() const {
        std::vector<Cell> out;
        for(auto const& [cell,s]:cells) if(s.hidden) out.push_back(cell);
        return out;
    }
};

struct FrameSprite {
    Vec center,color;
    double width,height,alpha;
    unsigned tile;
    // Sample only the two central texels of the ember tile for a square silhouette.
    double inset() const {return tile==65 ? 15.5 : .5;}
    // Every flame tile has an empty border of at least 6 by 3 texels. Leave
    // most of it out of the quad, so nearby flames blend fewer empty pixels.
    // The crop is centred: position, order and texel size do not change.
    bool cropped() const {return tile<64;}
    double insetX() const {return cropped() ? 5. : inset();}
    double insetY() const {return cropped() ? 2. : inset();}
    double drawnWidth() const {return cropped() ? width*(22./31.) : width;}
    double drawnHeight() const {return cropped() ? height*(28./31.) : height;}
};
inline double tone(double x) {
    return std::clamp(x*(2.51*x+.03)/(x*(2.43*x+.59)+.14),0.,1.);
}
// Bedrock uses alpha blending for particle sprites. Keep a stable subset
// of bright cores above shader cutoffs instead of fading every layer to
// nearly transparent. The expected coverage factor is 0.2.
inline double actorCoverage(uint32_t seed) {
    return random(seed,71)<.2f?.8:.05;
}
// Java composites a separate HDR fire buffer. Bedrock blends every layer
// over the scene. Limit projected overlap in a dense pile, but retain
// independent sparks, lifetimes, motion and the full set of heat sources.
inline float fragmentCoverage(Vec center,std::span<Source const> pile) {
    double overlap=0;
    for(auto const& s:pile) {
        if(s.kind!=Kind::BurningBody) continue;
        double const d=(s.p-center).sq();
        if(d<2.25) overlap+=(1.-d/2.25)*std::clamp(s.burnIntensity,0.f,1.f);
    }
    return float(4./std::max(4.,overlap));
}
inline FrameSprite appearance(Particle const& p,Settings const& cfg,double partial) {
    if(p.occluded) return {};
    partial=std::clamp(partial,0.,1.);
    double const age=p.priorAge+(p.age-p.priorAge)*partial;
    double const ratio=age/p.life;
    auto point=p.old+(p.p-p.old)*partial;
    double alpha=opacity(p.type,ratio,p.actor);
    if(p.type==Type::Puff) {
        double const size=.12+.38*ratio;
        return {point,{.32,.31,.30},size,size,.63*alpha,66};
    }
    double const scale=p.type==Type::Ember?1.:cfg.fireParticleScale*(p.actor?1.31:1.);
    bool const isFlame=flame(p.type);
    if(isFlame) {
        alpha=std::clamp(alpha*(.78+.27*p.fuel),0.,1.);
        alpha=std::pow(1.-std::pow(1.-alpha*.135,12.),double(cfg.fireOpacityPower))*.31;
        // A pile of fragments can overlap just like the cubes on a living
        // actor. Keep distinct cores in the alpha pass instead of creating
        // a solid orange wall. The solver still advances every particle.
        if(p.actor) alpha*=actorCoverage(p.seed);
    }
    // v190b scales mob dimensions by 1.31 but uploads pivotY unchanged.
    if(p.type==Type::Long) point.y+=.375*cfg.fireParticleScale;
    double const heat=std::clamp(1.-ratio+.18*p.noise,0.,1.);
    Vec color=p.soul?Vec{.05+.12*heat,.8,1.}:Vec{1.,.14+.42*heat,.012+.11*heat*heat};
    if(isFlame && p.actor && !p.soul) {
        // Bring the hot core up before tone mapping. At the end of the
        // particle lifetime the cooler outer ramp takes over.
        double const ramp=std::clamp((heat-.22)/.70,0.,1.);
        double const core=ramp*ramp*(3.-2.*ramp);
        color={1.,color.y+(.93-color.y)*core,color.z+(.82-color.z)*core};
    }
    if(p.type==Type::Ember) {
        double const hot=p.noise*p.noise*p.noise;
        color={1.,(120+125*hot)/255.,hot};
    }
    double const gain=cfg.fireEmissionPower*(isFlame?(p.actor && !p.soul?2.:.57):.85)*(.55+.45*heat);
    color={tone(color.x*gain),tone(color.y*gain),tone(color.z*gain)};
    unsigned const tile=isFlame?(unsigned(p.phase+35.*age)&63u):(p.type==Type::Ember?65u:64u);
    return {point,color,p.width*scale,p.height*scale,p.type==Type::Ember?alpha:std::min(.999,alpha),tile};
}

class Domain {
    std::map<Key,Emitter> active;
    std::vector<Particle> particles_;
    uint32_t serial=1;
    unsigned ticks=0;
    double time=0;
    void emit(Type type,Source const& src,float fuel,double phase,Emitter& owner,Part const* part=nullptr) {
        if(particles_.size()>=settings.limit()) return;
        Particle p;
        p.type=type;p.seed=serial++;p.soul=src.kind==Kind::SoulFire;
        p.actor=src.kind==Kind::BurningActor || src.kind==Kind::BurningBody;
        if(src.kind==Kind::BurningBody) {
            p.soul=src.soul;
            // Decide once per particle so the pattern never flashes on camera movement.
            p.occluded=flame(type) && owner.coverage<1.f && random(p.seed,131)>=owner.coverage;
        }
        p.owner=key(src,p.actor?src.emitterId:0);
        p.fuel=fuel;p.convPhase=phase;
        auto r=[&](unsigned lane){return random(p.seed,lane);};
        unsigned const lane=unsigned(type)*11u;
        Vec normal{0,1,0};
        double const offset=flame(type)?.025:(type==Type::Spark?.055:.07);
        Vec motion{};
        float size=1.f;
        if(p.actor) {
            auto const h=halfSize(src);
            double const angle=r(1)*6.283185307;
            normal={std::cos(angle),0,std::sin(angle)};
            p.p=src.p+Vec{normal.x*(h.x+.12),(r(2)*2.-1.)*h.y,normal.z*(h.z+.12)};
            motion=Vec{src.velocity.x,0,src.velocity.z}*20.;
            if(!motion.valid()) motion={};
            if(motion.sq()>400) motion=motion.unit()*20.;
            size=float(std::clamp((h.x+h.y+h.z)*.45,.5,1.));
            if(part) {
                auto const at=partPoint(*part,p.seed,.12);
                p.p=at.p;normal=at.normal;p.fuel=.82f;
                size=float(std::clamp((part->limb>0?part->limb:part->extent())*(2./3.)*1.25,.5,1.));
                motion={std::clamp(motion.x,-8.,8.),0,std::clamp(motion.z,-8.,8.)};
            }
        } else {
            if(src.fireNormal<6)normal=normals[src.fireNormal];
            p.p=spawnPoint(src,r(lane+1),r(lane+2),offset);
        }
        if(flame(type)) {
            bool const tall=type==Type::Long;
            p.speed=tall?.55f+.5f*r(5):.72f*(.75f+.5f*r(4));
            double const angle=r(tall?10:9)*6.283185307;
            Vec const radial{std::cos(angle),0,std::sin(angle)};
            auto const lean=motion.unit()*std::min(.42,.14*std::sqrt(motion.sq()));
            Vec const lateral{normal.x,0,normal.z};
            p.rise=(radial*.16+Vec{0,1,0}+lateral*(p.actor?.08:.06)-lean).unit();
            p.outward=(radial*(p.actor?.6:.84)+lateral*(p.actor?.4:.16)+
                Vec{0,part?.28+.18*std::max(0.,normal.y):normal.y<0?.18:.32,0}).unit();
            p.v=(normal.y<0 && !part?p.outward:p.rise)*p.speed;
            p.life=1.5f+.5f*r(tall?6:5);
            float const factor=(1+.6f*r(tall?9:8))*(p.actor?size:.84f+.26f*fuel);
            p.width=1.2f*factor;p.height=(tall?3.f:1.8f)*factor;
            p.phase=64*r(tall?7:6);p.noise=r(tall?8:7);
        } else if(type==Type::Spark || type==Type::Slow) {
            bool const slow=type==Type::Slow;
            double const scatter=slow?.65:1.2;
            p.v=normal*(slow?.35+.37*r(7):1.1+.95*r(7))+
                Vec{(r(4)-.5)*scatter,slow?.42:.94,(r(6)-.5)*scatter}-motion*.1;
            if(part) {
                double const angle=r(4)*6.283185307,spread=(r(6)-.5)*scatter,out=slow?.35+.37*r(7):1.1+.95*r(7);
                p.v=Vec{normal.x*out+std::cos(angle)*spread,std::max(slow?.4:.94,normal.y*out+(slow?.42:.94)),
                        normal.z*out+std::sin(angle)*spread}-motion*.1;
                size=std::clamp(size*1.5f,.4f,1.f);
            }
            p.life=slow?1.2f+1.2f*r(8):.48f+.57f*r(8);
            p.width=(slow?.052f:.034f)*(1+.6f*r(9))*size;
            p.height=(slow?.145f:.118f)*(1+.6f*r(9))*size;
            p.phase=r(10)*6.2831855f;p.noise=r(11);
        } else {
            p.p=type==Type::Ember ? src.p+Vec{.3*(r(1)-.5),.4*r(2),.3*(r(3)-.5)} :
                src.p+Vec{.35+.3*r(1),.35+.4*r(2),.35+.3*r(3)};
            p.life=float(20+p.seed%40)*.05f;p.noise=r(4);
            p.v=Vec{(r(5)-.5)*.3,.181,(r(6)-.5)*.3};
            // v190b uses a .14 half-size quad with only 2 of 16 texels lit per axis.
            p.width=p.height=type==Type::Ember ? 2.f*.14f*2.f/16.f : .14f;
        }
        if(p.actor) p.life*=.66f;
        if(unsigned(type)<4) ++owner.count[unsigned(type)];
        p.old=p.p;
        particles_.push_back(p);
        ++spawned[unsigned(type)];
    }

public:
    Settings settings;
    std::array<uint64_t,6> spawned{};
    std::span<Particle const> particles() const {return particles_;}
    // A block counts as replaced only while it owns a visible group of flames.
    bool covers(Source const& s) const {
        if(!settings.fireVfx || !smoke::fire(s.kind)) return false;
        auto id=key(s,0);
        for(uint8_t n=0;n<6;++n) {
            id.normal=n;
            auto const it=active.find(id);
            if(it!=active.end() && it->second.last==ticks && it->second.count[0]+it->second.count[1]>=4)return true;
        }
        return false;
    }
    void clear() {active.clear();particles_.clear();spawned={};serial=1;ticks=0;time=0;}
    template<class Solid>
    void tick(Vec eye,std::span<Source const> sources,smoke::Settings const& smokeCfg,bool nether,Solid solid,std::span<Vec const> embers={},
              std::span<Body const> bodies={}) {
        if(!smoke::valid(eye) || !settings.valid() || !settings.enabled()) {clear();return;}
        double const range=std::max(8.,double(smokeCfg.smokePhysicsRange))+4.;
        ++ticks;
        for(auto& p:particles_) {p.old=p.p;p.priorAge=p.age;}
        // Two 25 ms input steps preserve the 1.69 time scale below Java's 50 ms clamp.
        constexpr double dt=.025*1.69;
        auto const simulating=smokeCfg.runs(nether);
        // v190b gates extra puffs on the selected mode, even where spawning is disabled.
        bool const extraPuffs=settings.fireSmokeParticles && smokeCfg.smokeMode=="OFF";
        for(unsigned j=0;j<2;++j) {
            time+=dt;
            auto expired=[&](Particle& p){
                bool const extra=p.type==Type::Ember || p.type==Type::Puff;
                if(extra && j) return false;
                p.age+=extra?.05f:float(dt);
                if(p.age>=p.life || !smoke::valid(p.p) || (p.p-eye).sq()>range*range) return true;
                if(extra) {
                    if(p.type==Type::Ember) {
                        p.v.y+=.003;
                        p.v=p.v+emberCurl(p,ticks);
                        p.p=p.p+p.v;
                        p.v=p.v.times({.999,.98,.999});
                    } else p.p=p.p+p.v*.5;
                } else advance(p,dt,time,flame(p.type) && solid(p.p+Vec{0,.3,0}));
                return !smoke::valid(p.p) || (!flame(p.type) && solid(p.p));
            };
            std::erase_if(particles_,[&](Particle& p){
                if(!expired(p)) return false;
                if(unsigned(p.type)<4) {
                    auto found=active.find(p.owner);
                    if(found!=active.end()) {
                        auto& count=found->second.count[unsigned(p.type)];
                        if(count) --count;
                    }
                }
                return true;
            });
            size_t admitted=0;
            for(auto const& s:sources) {
                bool const body=s.kind==Kind::BurningBody;
                bool const actor=body || s.kind==Kind::BurningActor;
                if((body?!settings.burnsBodies():(actor?!settings.mobFireVfx:!smoke::fire(s.kind))) ||
                   !smoke::valid(s.p) || (s.p-eye).sq()>=range*range) continue;
                if(++admitted>256) break;
                auto const id=key(s,actor?s.emitterId:0);
                auto& e=active[id];
                if(body && !j) e.coverage=fragmentCoverage(s.p,sources.first(std::min<size_t>(sources.size(),256)));
                double const phase=s.p.x*.73+s.p.y*1.17+s.p.z*.43+1.91*s.fireNormal;
                bool const fresh=!e.last || ticks-e.last>1;
                if(!actor && (fresh || (j==0 && ticks%3==0))) {
                    if(fresh) e.fuel=.72f;
                    auto c=s.p+Vec{.5,.5,.5};
                    // Open sides lie in the plane of the face. Only upward faces get the bonus.
                    bool const up=s.fireNormal==1 || s.fireNormal>=6;
                    auto const n=up?Vec{0,1,0}:normals[s.fireNormal];
                    Vec const u=n.x?Vec{0,1,0}:Vec{1,0,0},v=n.z?Vec{0,1,0}:Vec{0,0,1};
                    auto blocked=[&](Vec pos) {
                        if constexpr(requires {solid(pos,true);}) return solid(pos,true);
                        else return solid(pos);
                    };
                    int const free=4-int(blocked(c+u))-int(blocked(c-u))-int(blocked(c+v))-int(blocked(c-v));
                    double const target=std::clamp((up?.60:.48)+.085*free+.07*std::sin(time*.58+phase),.22,1.);
                    e.fuel+=float((target-e.fuel)*(1.-std::exp(-2.4*(fresh?1.:dt*6))));
                }
                e.last=ticks;
                auto spawn=[&](Type type){emit(type,s,e.fuel,phase,e);};
                if(!actor && !settings.fireVfx) continue;
                if(!actor && extraPuffs && !j && random(serial++,18)<.18f)
                    spawn(Type::Puff);
                constexpr float initial[]={16,16,3,1};
                constexpr float rates[]={20,20,4,1.2f};
                constexpr float actorRates[]={4,3,.8f,.25f};
                // Without captured cubes a mob keeps one emitter around its bounds.
                std::span<Part const> parts;
                std::span<uint8_t const> limbs;
                if(actor && !body && s.emitterId) for(auto const& b:bodies) if(b.emitter==s.emitterId) {
                    parts=std::span(b.parts).first(std::min<size_t>(b.parts.size(),128));
                    if(b.parts.size()<=128 && b.grouped()) limbs=b.limbs;
                    break;
                }
                float const crowd=parts.empty()?1.f:float(std::min<size_t>(limbs.empty()?parts.size():limbs.size(),32));
                for(unsigned k=0;k<4;++k) {
                    float const amount=actor?settings.mobFireParticleAmount*(body?s.burnIntensity:crowd):settings.fireParticleAmount;
                    if(fresh && !actor)
                        for(int n=int(std::round(initial[k]*amount));n>0;--n) spawn(Type(k));
                    e.carry[k]+=float(dt)*amount*(actor?actorRates[k]:rates[k]);
                    auto const count=unsigned(e.carry[k]);
                    e.carry[k]-=float(count);
                    constexpr unsigned caps[]={43,43,12,6};
                    for(unsigned n=0;n<count && (actor || e.count[k]<caps[k]);++n) {
                        if(parts.empty()) {spawn(Type(k));continue;}
                        size_t pick;
                        if(limbs.empty()) pick=e.next++%parts.size();
                        else {
                            size_t const at=e.next++%limbs.size();
                            size_t const first=std::accumulate(limbs.begin(),limbs.begin()+ptrdiff_t(at),size_t{});
                            pick=first+piece(parts.subspan(first,limbs[at]),random(serial,12));
                        }
                        auto const& part=parts[pick];
                        if(part.valid()) emit(Type(k),s,e.fuel,phase,e,&part);
                    }
                }
            }
        }
        // Keep the flame budget available even below a dense smoke ceiling.
        if(simulating && settings.smokeEmberParticlesAmount>0 && !embers.empty()) {
            size_t live=std::count_if(particles_.begin(),particles_.end(),[](auto const& p){return p.type==Type::Ember;});
            size_t const cap=std::min<size_t>(512,(settings.limit()+3)/4);
            Emitter owner{};
            for(auto const& point:embers) {
                if(live>=cap || particles_.size()>=settings.limit()) break;
                if(!smoke::valid(point) || (point-eye).sq()>=range*range) continue;
                emit(Type::Ember,{Kind::Fire,point},1,0,owner);
                ++live;
            }
        }
        std::erase_if(active,[&](auto const& pair){return pair.second.last!=ticks && pair.second.count==std::array<unsigned,4>{};});
    }
};
}
