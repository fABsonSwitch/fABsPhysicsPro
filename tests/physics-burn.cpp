#include "BurningDebris.h"
#include "RagdollFire.h"
#include <cassert>
#include <iostream>

namespace c=physics_pro::combustion;
namespace r=physics_pro::ragdoll;
namespace d=physics_pro::debris;
namespace s=physics_pro::smoke;
using s::Heat;
using d::Vec;
static bool near(double a,double b){return std::abs(a-b)<.00001;}
static void clockTest() {
    auto unit=[](){return .5f;};
    c::Clock burn;
    float life=1.25f;
    assert(burn.ignite(life,.5f,false,unit) && life==8 && burn.duration==8 && burn.burning());
    assert(near(burn.smokeTimer,.27) && near(burn.soundTimer,.6));
    burn.advance(4);
    assert(burn.progress==.5f && burn.scale()==1 && burn.intensity()==.5f && near(burn.light(),.53));
    assert(!burn.ignite(life,.5f,true,unit) && burn.soul && burn.remaining==4);
    assert(burn.smokePulse(.3f) && near(burn.smokeTimer,.8));
    assert(burn.soundPulse(.7f,unit) && near(burn.soundTimer,1.025));
    burn.advance(3.52);
    assert(near(burn.scale(),.5) && !burn.spent());
    burn.advance(.5);
    assert(burn.spent() && burn.scale()==0 && near(burn.light(),.06) && burn.intensity()==0);
    assert(!burn.ignite(life,.5f,true,unit));
    burn.extinguish();life=.01f;
    assert(burn.ignite(life,.5f,true,unit) && life==.01f && burn.duration==.05f);
    burn.extinguish();life=.5f;
    assert(burn.ignite(life,.5f,false,unit) && life==.5 && burn.duration==.5 && !burn.soul);
}
struct Scene {
    bool valid(Vec,double) const {return true;}
    bool open(Vec) const {return false;}
    Vec wind(Vec) const {return {};}
    template<class Visit> bool visit(d::Bounds,Visit) const {return true;}
};
static void smokeAndAudio() {
    c::Session session;
    c::Clock clock;
    auto hot=[](int,int,int){return Heat::Lava;};
    float life=4;
    auto p=Vec{.5,.5,.5};
    std::vector<s::Source> sources;
    for(int i=0;i<15;++i) session.begin(true);
    session.observe(clock,life,.5f,p,{},Vec{},1,sources,hot);
    assert(session.credit==2 && sources.size()==1 && near(sources.front().halfExtents.y,.12));
    clock.advance(4);
    sources.clear();
    for(int i=0;i<3;++i) {
        clock.soundTimer=clock.smokeTimer=0;
        session.observe(clock,life,.5f,p,{.1,.4,.1},{20,-3,20},uint64_t(i+2),sources,hot);
    }
    assert(session.count==2 && session.credit==0 && session.stats.smoke==3);
    for(auto const& cue:session.sounds)
        assert(cue.gain>=.35 && cue.gain<=.6 && cue.pitch>=.3 && cue.pitch<=1 && (cue.point-p).sq()==0);
    auto const& sample=sources.front();
    assert(sample.burnSmoke && sample.burnIntensity==.5f);
    Scene scene;
    s::Domain domain;
    auto one=std::span<s::Source const>(&sample,1);
    assert(domain.tick(.001,{},false,one,scene)==1);
    auto const first=domain.particles().front();
    assert((first.velocity-Vec{3,-2,3}).sq()==0 && near(first.p.y,.7));
    assert(first.radius>=.15*.22*.6*.75 && first.radius<=.15*.22*.6*1.25);
    assert(domain.tick(.001,{},true,one,scene)==0);
    domain.settings.smokeInNether=true;
    domain.settings.smokeMode="VOLUMETRIC";
    assert(domain.tick(.001,{},true,one,scene)==1 && domain.particles()[0].velocity.sq()==0);
    sources.clear();
    session.begin(false);
    clock.smokeTimer=0;
    session.observe(clock,life,.5f,p,{},{},1,sources,hot);
    assert(!sources[0].burnSmoke);
    auto mixed=[](int x,int,int){return x==1?Heat::Water:Heat::Soul;};
    session.observe(clock,life,.5f,p,{.8,.5,.5},{},1,sources,mixed);
    assert(!clock.burning() && session.stats.extinguished==1);
    session.budget=1;
    session.observe(clock,life,.5f,p,{.8,.5,.5},{},1,sources,mixed);
    assert(!clock.burning() && session.stats.limited==1);
}
static void worldTest() {
    d::World world;
    d::Break b{{0,2,0},"oak_planks"};
    b.flammable=true;b.rule={d::Mode::Blocky,2,0,1};
    world.config.dimension[0].gravity={};
    assert(world.spawn({&b,1},{}).spawned==1);
    s::BurningDebris burn;
    std::vector<s::Source> sources;
    burn.collect(world.fireTargets(),sources,[](int,int,int){return Heat::Fire;});
    assert(burn.ignited==1 && world.bodies()[0].life==8);
    d::Air air;
    auto step=[&](){return world.advance(.25,0,air,[](d::Impact){});};
    for(int i=0;i<31;++i) assert(step().retired==0);
    assert(world.bodies()[0].fire.scale()<.27f && world.bodies()[0].fire.light()<.1f);
    assert(step().retired==1 && world.bodies().empty());
}
struct Choice {
    r::policy::Appearance appearance(float t) const {return r::policy::appearance(t);}
};
static void rigTest() {
    r::Part parts[2]{};
    parts[0].offset={.5,0,0};parts[1].offset={-.5,0,0};
    r::Connection edges[]{{0,1}};
    auto rig=r::load(parts,edges,{}).value();
    rig.attachments.push_back({0,2,{.1,.1,0},true});
    r::Seed seeds[]{{{.5,.5,.5},{.25,.25,.25}},{{-.5,.5,.5},{.25,.25,.25}},{{.6,.6,.5}}};
    r::Dynamics sim;
    assert(sim.initialize(rig,seeds));
    r::PartFire fire;
    c::Session session;
    session.begin(true);
    auto hot=[](int x,int,int){return x==0?Heat::Soul:Heat::Clear;};
    auto base=[](size_t){return 10.f;};
    std::vector<s::Source> sources;
    fire.collect(sim,14,base,.5f,session,sources,hot);
    assert(fire.tracked() && sources.size()==1 && sources[0].soul && !sim.broken(0));
    assert(fire.advance(sim,base,7.52));
    assert(near(fire.visual(sim,0,0,Choice{}).scale,.5));
    assert(near(fire.visual(sim,2,0,Choice{}).scale,.5));
    assert(fire.visual(sim,1,10,Choice{}).scale==1 && fire.color(sim,1)==1 && fire.color(sim,0)<.12f);
    assert(fire.advance(sim,base,.5));
    assert(sim.broken(0) && !sim.thermalBody(0) && !sim.impulse(0,{0,1,0}));
    assert(!fire.visual(sim,2,10,Choice{}).drawable());
    d::Air air;
    auto continued=sim.advance(.05,air);
    assert(!continued.invalid && continued.steps==2 && sim.breaks().empty());
    assert(sim.pose(1)->position.y<.5 && sim.pose(0)->position.y==.5);
    assert(!fire.advance(sim,[](size_t){return 0.f;},.05));
}
int main() {
    clockTest();smokeAndAudio();worldTest();rigTest();
    std::cout<<"Fire timing, overlap, budgets, smoke mode, Nether, expiry, joint removal and overlays passed\n";
}
