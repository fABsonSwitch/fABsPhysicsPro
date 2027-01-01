#pragma once
#include "BlockDebrisMesh.h"
#include "BodyFire.h"
#include "Performance.h"
#include "BlockDebrisExplosion.h"
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace physics_pro::debris {
enum class Mode : unsigned {Fractured, Blocky, Particles, Off, MainRule, Crumbled};
struct Rule {
    Mode mode=Mode::MainRule;
    double lifetime=100,variance=30,scale=8;
};
struct Dimension {
    Vec gravity{0,-9.81,0},buoyancy{0,2,0};
};
struct Settings {
    Rule main{Mode::Fractured,4,3,1};
    std::array<Dimension,3> dimension{};
    double range=96,playback=1,despawn=.5;
    uint32_t maxObjects=10000;
    bool enabled=true;
};
// Retain the palette entry and the block's original texture-variation seed.
// Never retain the world, a block pointer, or atlas UVs across resource reloads.
struct SourceState {
    int x{},y{},z{};
    uint32_t runtime{};
    bool captured{};
    bool operator==(SourceState const&) const = default;
};
struct Break {
    Vec block;
    std::string name;
    Bounds model{}; // local block units
    Rule rule{};
    uint32_t data{};
    std::optional<double> despawn{};
    bool flammable{};
    SourceState origin{};
    bool hinged{};
};
inline Rule resolve(Rule rule,Settings const& config) {
    if(rule.mode==Mode::MainRule) rule.mode=config.main.mode;
    if(rule.lifetime==100) rule.lifetime=config.main.lifetime;
    if(rule.variance==30) rule.variance=config.main.variance;
    if(rule.scale==8) rule.scale=config.main.scale;
    if(!config.enabled || !(rule.scale>0 && rule.scale<=8) ||
       !(rule.lifetime>=0 && rule.lifetime<=100 && rule.variance>=0 && rule.variance<=30) ||
       rule.mode==Mode::MainRule || unsigned(rule.mode)>5) rule.mode=Mode::Off;
    return rule;
}
// PhysicsWorld.calculateLifetime evaluates the block's two operands as floats.
inline double sampledLife(Rule const& rule,double unit,double speed) {
    float const extra=float(unit)*float(rule.variance);
    return std::max(speed,double(float(rule.lifetime)+extra));
}
inline bool inRange(Vec eye,Vec block,double range) {
    return eye.valid() && block.valid() && range>0 &&
        (range>319.999 || (eye-block).sq()<range*range);
}
inline bool excluded(std::string_view name) {
    if(name.starts_with("minecraft:")) name.remove_prefix(10);
    return name.empty() || name=="air" || name=="fire" || name=="soul_fire" || name=="tnt" || name=="piston_head" ||
        name=="piston_arm_collision" || name=="sticky_piston_arm_collision" ||
        name=="moving_block" || name=="barrier" || name=="structure_void";
}
inline double chance(size_t active,uint32_t limit) {
    return active>limit ? 0. : double(active)>limit*.7 ? .05 : double(active)>limit*.4 ? .3 : 1.;
}
inline double fractureChance(double base,size_t elements) {
    return elements==1 ? 1. : elements>10 ? std::min(.3,base) : base;
}
inline double particleChance(double base,size_t updates) {
    return updates>8 ? std::min(.1,base) : updates==1 ? std::max(.1,base) : base;
}
struct Body {
    uint64_t id{};
    std::string name;
    uint32_t data{};
    Mode mode{};
    Vec previous{},position{},velocity{},angular{};
    Rotation prior{},rotation{};
    Vec size{};
    Shape shape,collision;
    double life{},duration{},despawn{},u{},v{},uvSize=1;
    unsigned still{};
    bool wet=false,sleeping=false,transientParticle=false,sprintParticle=false;
    uint64_t lastSoundNs{},fireId{};
    combustion::Clock fire{};
    bool flammable{};
    SourceState origin{};
    double volume() const {return collision->volume*size.x*size.y*size.z;}
    double mass() const {return .1*volume();}
    double scale() const {return despawn>0 ? std::clamp(life/despawn,0.,1.) : 1.;}
    Vec point(Vec vertex,double partial=1.) const {
        auto local=(vertex-shape->box.center()).times(size)*scale();
        double t=std::clamp(partial,0.,1.);
        return previous+(position-previous)*t+prior.between(rotation,t).apply(local);
    }
    Vec extent(Rotation const& rot) const {
        Vec half=collision->box.size().times(size)*.5;
        Vec x=rot.apply({half.x,0,0}),y=rot.apply({0,half.y,0}),z=rot.apply({0,0,half.z});
        Vec e{};
        for(int i=0;i<3;++i) e[i]=std::abs(x[i])+std::abs(y[i])+std::abs(z[i]);
        return e;
    }
    Vec extent() const {return extent(rotation);}
};
struct Fluid {
    bool wet=false;
    Vec flow{};
    // A present ocean sample supersedes the ordinary fluid test. Its y is
    // signed displacement relative to the body center.
    std::optional<Vec> wave{};
};
struct Impact {Vec position;double radius,speed;uint64_t id;};
// Optional fixed-step interaction with local debris only. All references are
// borrowed for the duration of the call. A null partner represents terrain.
struct StepEvents {
    virtual ~StepEvents()=default;
    virtual void drive(std::span<Body>,double) {}
    virtual void contact(Body&,Body*,Vec,Vec,double) {}
    virtual void expired(Body const&) {}
    virtual void finishStep() {}
};
struct Stats {
    uint32_t accepted{},skipped{},spawned{},limited{},retired{},sleeping{},wet{},entered{},contacts{},steps{};
    uint32_t pairs{},pairLimit{};
    uint32_t explosions{},blastBodies{};
};
struct Air {
    Fluid fluid(Vec) const {return {};}
    template<class F> bool visit(Bounds,F&&) const {return true;}
};
inline Vec acceleration(Dimension const& dim,Fluid const& f) {
    if(f.wave ? f.wave->y<0 : !f.wet) return dim.gravity;
    auto a=dim.buoyancy+f.flow*4.6;
    if(f.wave) a=a+dim.buoyancy*f.wave->y-Vec{f.wave->x*3.,0,f.wave->z*3.};
    return a;
}
class World {
    std::vector<Body> active;
    struct Proxy {size_t index;double left,right,radius;};
    std::vector<Proxy> proxies;
    std::array<Pattern,32> library;
    Random rng;
    uint64_t sequence=0;
    double accumulator=0;
    static constexpr double dt=.025;
    static constexpr uint32_t hardLimit=10000;
    Pattern const& pieces(bool small,bool voxel,unsigned i) {
        auto& pattern=library[(voxel?16:0)+(small?0:3)+i];
        if(pattern.empty()) pattern=mesh::generate(small,i,voxel);
        return pattern;
    }
    void emit(Break const& source,Rule rule,Shape const& shape,Vec p,Vec size,Stats& result,
              Shape const& collision={}) {
        if(active.size()>=std::min(config.maxObjects,hardLimit)) {++result.limited;return;}
        auto& b=active.emplace_back();
        b.collision=collision ? collision : shape;
        b.origin=source.origin;
        b.flammable=source.flammable;b.name=source.name;b.data=source.data;b.shape=shape;b.size=size;b.mode=rule.mode;b.id=++sequence;
        b.despawn=std::clamp(source.despawn.value_or(config.despawn),0.,100.);
        b.duration=b.life=sampledLife(rule,rng.unit(),b.despawn);
        b.position=b.previous=p;
        Vec dir{rng.unit()-.5,rng.unit()-.5,rng.unit()-.5};
        if(rule.mode==Mode::Particles) {
            b.velocity=(dir+Vec{0,.5,0}).unit()*3.;
            b.u=rng.unit()*.75;b.v=rng.unit()*.75;b.uvSize=.25;
        } else b.velocity=dir*9.;
        ++result.spawned;
    }
    void particles(Break const& source,Rule rule,double probability,Stats& result) {
        auto span=source.model.size();
        int count[3];
        for(int i=0;i<3;++i) {
            span[i]=std::min(1.,span[i]);
            count[i]=std::max(2,int(std::ceil(span[i]*4)));
        }
        for(int x=0;x<count[0];++x) for(int y=0;y<count[1];++y) for(int z=0;z<count[2];++z) {
            if(rng.unit()>probability) continue;
            Vec cell{(x+.5)/count[0],(y+.5)/count[1],(z+.5)/count[2]};
            double s=(.07+.06*rng.unit())*rule.scale;
            emit(source,rule,mesh::cube(),source.block+source.model.min+cell.times(span),{s,s,s},result);
        }
    }
    void fracture(Break const& source,Rule rule,double probability,Stats& result) {
        // When a simulated leaf detaches, emit small chips as feedback
        // even if no animated door was in the visible hardware budget.
        if(source.hinged && source.rule.mode==Mode::MainRule) {
            auto chips=rule;
            chips.mode=Mode::Particles;
            for(unsigned i=0;i<6;++i) {
                Vec sample{rng.unit(),rng.unit(),rng.unit()};
                double side=(.08+.05*rng.unit())*chips.scale;
                emit(source,chips,mesh::cube(),source.block+source.model.min+sample.times(source.model.size()),
                     {side,side,side},result);
            }
            return;
        }
        double volume=source.model.volume();
        Vec center=source.block+source.model.center();
        Vec size=source.model.size()*rule.scale;
        if(rule.mode==Mode::Blocky || rng.unit()>=probability || volume<.05) {
            emit(source,rule,mesh::cube(),center,size,result);
            return;
        }
        bool small=volume<.9 || probability<.5 || double(active.size())>config.maxObjects*.4;
        auto const variant=unsigned(rng.unit()*(small?3:13));
        auto const& visual=pieces(small,rule.mode==Mode::Crumbled,variant);
        auto const& physics=pieces(small,false,variant);
        for(size_t i=0;i<visual.size();++i) {
            auto const& shape=visual[i];
            auto p=center+(shape->box.center()-Vec{.5,.5,.5}).times(size);
            emit(source,rule,shape,p,size,result,physics[i]);
        }
    }
    // Sweep broad phase with an explicit work bound. A compact interior
    // sphere approximates convex contacts between separate pieces.
    void contacts(Stats& result,StepEvents* events) {
        if(active.size()<2 || !checksPerBody) return;
        proxies.clear();
        for(size_t i=0;i<active.size();++i) {
            auto const& b=active[i];
            if(b.life<=1.e-10) continue;
            auto const d=b.collision->box.size().times(b.size);
            double const radius=.5*std::min({d.x,d.y,d.z,std::cbrt(b.volume())});
            proxies.push_back({i,b.position.x-radius,b.position.x+radius,radius});
        }
        std::sort(proxies.begin(),proxies.end(),[](auto const& a,auto const& b){
            return a.left!=b.left ? a.left<b.left : a.index<b.index;
        });
        size_t checks=0;
        for(size_t i=0;i<proxies.size();++i) {
            auto const l=proxies[i];
            auto& a=active[l.index];
            for(size_t j=i+1;j<proxies.size() && proxies[j].left<l.right;++j) {
                if(++checks>active.size()*checksPerBody) {++result.pairLimit;return;}
                auto const r=proxies[j];
                auto& b=active[r.index];
                if(a.sleeping && b.sleeping) continue;
                Vec delta=b.position-a.position;
                double const range=l.radius+r.radius;
                if(delta.sq()>=range*range) continue;
                double const distance=std::sqrt(delta.sq());
                auto const n=distance>1.e-10 ? delta*(1./distance) : Vec{1,0,0};
                auto const relative=b.velocity-a.velocity;
                double const incident=relative.dot(n);
                double const impulse=std::clamp((range-distance-.001)*.2/dt,0.,.5)-incident;
                if(impulse<=0) continue;
                auto const tangent=relative-n*incident;
                auto const shear=tangent*(std::min(1.,impulse/std::max(1.e-10,std::sqrt(tangent.sq()))));
                auto const correction=n*impulse-shear;
                double const share=a.mass()/(a.mass()+b.mass());
                a.velocity=a.velocity-correction*(1.-share);
                b.velocity=b.velocity+correction*share;
                a.angular=a.angular+n.cross(shear)*((1.-share)/std::max(.025,l.radius));
                b.angular=b.angular+n.cross(shear)*(share/std::max(.025,r.radius));
                if(events) {
                    double const reduced=share*b.mass();
                    events->contact(a,&b,a.position+n*((distance+l.radius-r.radius)*.5),
                                    correction*reduced,impulse*reduced/dt);
                }
                ++result.pairs;
            }
        }
    }
    // Swept axial motion resolves full blocks and individual collision boxes.
    template<class Scene>
    static bool move(Body& b,Scene& scene,Stats& result,StepEvents* events) {
        Vec half=b.extent(),p=b.position,step=b.velocity*dt;
        Bounds area{p-half,p+half};
        area.include(p+step-half);area.include(p+step+half);
        Vec pad{.001,.001,.001};
        area.min=area.min-pad;area.max=area.max+pad;
        bool grounded=false;
        Vec contactPoint{},strongest{};
        double normalImpulse=0;
        // Rotation can enter terrain even when buoyancy already points away
        // from it. Prefer the previous support plane over an adjacent seam.
        Vec const priorHalf=b.extent(b.prior);
        auto separate=[&](Bounds const& box) {
            if(!box.valid()) return;
            Vec const d=p-box.center(),extent=box.size()*.5;
            double best=1.e20;
            int axis=0;
            bool known=false;
            for(int i=0;i<3;++i) {
                double const distance=std::abs(d[i])-extent[i];
                double const depth=half[i]-distance;
                if(depth<=1.e-10) return;
                bool const fromOutside=distance+1.e-9>=priorHalf[i];
                if((fromOutside && !known) || (fromOutside==known && depth<best)) {
                    axis=i;best=depth;known=fromOutside;
                }
            }
            p[axis]+=std::copysign(best,d[axis]);
        };
        if(!scene.visit(area,separate)) return false;
        for(int axis:{1,0,2}) {
            double move=step[axis];
            if(move==0) continue;
            int a=(axis+1)%3,c=(axis+2)%3;
            double sign=move>0 ? 1. : -1.;
            bool hit=false;
            auto scan=[&](Bounds const& box) {
                if(!box.valid() || p[a]+half[a]<=box.min[a] || p[a]-half[a]>=box.max[a] ||
                   p[c]+half[c]<=box.min[c] || p[c]-half[c]>=box.max[c]) return;
                double face=sign>0?box.min[axis]:box.max[axis];
                auto distance=(face-p[axis])*sign;
                if(distance<0) return;
                double allowed=distance-half[axis];
                if(allowed>move*sign) return;
                move=sign*allowed;
                hit=true;
            };
            if(!scene.visit(area,scan)) return false;
            p[axis]+=move;
            if(hit) {
                ++result.contacts;
                double normalSpeed=std::abs(b.velocity[axis]);
                b.velocity[axis]=0;
                double tangent=std::sqrt(b.velocity.sq());
                auto slip=b.velocity*(std::min(1.,normalSpeed/std::max(1.e-9,tangent)));
                b.velocity=b.velocity-slip;
                Vec n{};n[axis]=-sign;
                if(events) {
                    auto const impulse=(n*normalSpeed-slip)*b.mass();
                    normalImpulse+=normalSpeed*b.mass();
                    if(impulse.sq()>strongest.sq()) {
                        strongest=impulse;
                        contactPoint=p-n*half[axis];
                    }
                }
                b.angular=(b.angular+n.cross(slip)*(1./std::max(.025,half[axis])))*.8;
                grounded=true;
            }
        }
        b.position=p;
        if(events && grounded) events->contact(b,nullptr,contactPoint,strongest,normalImpulse/dt);
        if(grounded && b.velocity.sq()<.0004 && b.angular.sq()<.0025) {
            if(++b.still>=12) {b.velocity={};b.angular={};b.sleeping=true;}
        } else {b.still=0;b.sleeping=false;}
        return true;
    }
public:
    Settings config{};
    size_t checksPerBody=performance::pairMaximum;
    size_t applyLimits(performance::Limits const& limits,Vec eye,uint64_t held) {
        checksPerBody=size_t(std::clamp(limits.collisionChecksPerBody,0,performance::pairMaximum));
        bool const cleanup=limits.cleanupOutsideRange && eye.valid() && config.range<=319.999;
        return performance::trim(active,std::min(config.maxObjects,hardLimit),held,cleanup,
            [&](Body const& body){return !inRange(eye,body.position,config.range);});
    }
    BlastQueue blasts;
    explicit World(uint32_t seed=0x29ab76U):rng{seed} {}
    std::span<Body const> bodies() const {return active;}
    std::span<Body> fireTargets() {return active;}
    // Fresh single-particle spawns (cracks or remote particles) must share
    // this world's ID sequence, active-object cap and fixed-step collision.
    bool admitParticle(Body b) {
        if(!config.enabled || active.size()>=std::min(config.maxObjects,hardLimit) ||
           b.mode!=Mode::Particles || b.name.empty() || !b.position.valid() ||
           !b.velocity.valid() || !b.angular.valid() || !b.size.valid() ||
           !(b.size.x>0 && b.size.x<=1 && b.size.x==b.size.y && b.size.y==b.size.z) ||
           !(b.life>0 && std::isfinite(b.life) && b.life>=b.despawn && b.despawn>=0) ||
           !(b.uvSize==.25 && b.u>=0 && b.u<=.75 && b.v>=0 && b.v<=.75)) return false;
        b.id=++sequence;
        b.shape=b.collision=mesh::cube();
        b.previous=b.position;
        b.prior=b.rotation={};
        b.duration=b.life;
        b.still=0;b.wet=b.sleeping=false;b.transientParticle=true;
        active.push_back(std::move(b));
        return true;
    }
    void clear() {active.clear();blasts.clear();accumulator=0;}
    double partial() const {return accumulator/dt;}
    Stats spawn(std::span<Break const> updates,Vec eye) {
        Stats result;
        size_t fractureCount=0;
        auto valid=[&](Break const& e,Rule rule) {
            auto span=e.model.size();
            return rule.mode!=Mode::Off && !excluded(e.name) && inRange(eye,e.block,config.range) &&
                   e.model.valid() && span.x<=2 && span.y<=2 && span.z<=2;
        };
        for(auto const& e:updates) {
            auto rule=resolve(e.rule,config);
            if(!valid(e,rule)) {++result.skipped;continue;}
            ++result.accepted;
            if(rule.mode==Mode::Blocky) fracture(e,rule,0,result);
            else if(rule.mode==Mode::Particles)
                particles(e,rule,particleChance(chance(active.size(),config.maxObjects),updates.size()),result);
            else ++fractureCount;
        }
        double probability=fractureChance(chance(active.size(),config.maxObjects),fractureCount);
        for(auto mode:{Mode::Fractured,Mode::Crumbled}) for(auto const& e:updates) {
            auto rule=resolve(e.rule,config);
            if(rule.mode==mode && valid(e,rule)) fracture(e,rule,probability,result);
        }
        return result;
    }
    template<class Scene,class Splash>
    Stats advance(double seconds,unsigned dimension,Scene& scene,Splash&& splash,StepEvents* events=nullptr) {
        Stats result;
        if(!config.enabled || dimension>=3 || !(seconds>0) || !std::isfinite(seconds) ||
            !(config.playback>0) || !std::isfinite(config.playback)) return result;
        auto const dim=config.dimension[dimension];
        if(!dim.gravity.valid() || !dim.buoyancy.valid()) return result;
        accumulator+=std::min(.25,seconds*config.playback);
        while(accumulator+1.e-12>=dt) {
            accumulator=std::max(0.,accumulator-dt);
            ++result.steps;
            for(auto& b:active) {
                b.life-=dt;
                if(b.fire.burning()) {
                    b.fire.advance(dt);
                    if(b.fire.spent()) b.life=-.001;
                }
                if(b.life<=1.e-10) {
                    if(events) events->expired(b);
                    ++result.retired;continue;
                }
                b.previous=b.position;b.prior=b.rotation;
                auto f=scene.fluid(b.position);
                bool wet=f.wave ? f.wave->y>=0 : f.wet;
                auto a=acceleration(dim,f);
                if(!a.valid()) {b.life=0;++result.retired;continue;}
                if(!b.wet && wet && std::abs(b.velocity.y)>4.52) {
                    splash(Impact{b.position,std::sqrt(b.extent().sq()),std::abs(b.velocity.y),b.id});
                    ++result.entered;
                }
                b.wet=wet;
                b.velocity=b.velocity+a*dt;
                if(wet) {
                    b.velocity=b.velocity*(1.-2.355*dt);
                    b.angular=b.angular*(1.-2.355*dt);
                }
            }
            auto const forces=blasts.step(active);
            result.explosions+=forces.fired;
            result.blastBodies+=forces.affected;
            if(events) events->drive(active,dt);
            contacts(result,events);
            for(auto& b:active) {
                if(b.life<=1.e-10) continue;
                b.rotation.advance(b.angular,dt);
                if(!move(b,scene,result,events)) {b.life=0;++result.retired;}
            }
            if(events) events->finishStep();
            std::erase_if(active,[](Body const& b){return !(b.life>1.e-10);});
        }
        for(auto const& b:active) {result.sleeping+=b.sleeping;result.wet+=b.wet;}
        return result;
    }
};
}
