#include "RagdollDynamics.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::ragdoll;
namespace debris=physics_pro::debris;
static constexpr debris::Dimension zero{{},{}};
static constexpr double dt=.025;
static debris::Air air;

static Rotation turn(Vec n,double radians) {return {n*std::sin(.5*radians),std::cos(.5*radians)};}
static Rig pairRig(Mode mode=Mode::Articulated,float limit=1.f,bool centered=false) {
    Part parts[2]{};
    if(!centered) {parts[0].offset={.5,0,0};parts[1].offset={-.5,0,0};}
    Connection const edges[]{{0,1}};
    return load(parts,edges,{mode,limit}).value();
}
static Rig one() {Rig r;r.roots={0};r.bodies={0};return r;}
struct Field {
    std::vector<debris::Bounds> blocks;
    std::optional<Plane> slope;
    bool wet=false;
    unsigned reads=0,fail=0;
    debris::Fluid fluid(Vec) const {return {wet};}
    template<class Fn> bool visit(debris::Bounds area,Fn&& fn) {
        assert(area.valid());
        for(auto const& b:blocks) fn(b);
        if(slope) fn(*slope);
        return ++reads!=fail;
    }
};
static void thresholds() {
    Seed pair[2]{{{.5,0,0}},{{-.5,0,0}}};
    Dynamics d;
    for(auto mode:{Mode::Articulated,Mode::Breakable,Mode::BreakableBlood}) {
        for(float threshold:{-.5f,0.f,1.f,2.f,3.f}) {
            // Equal .1 masses pulling apart at relative speed 1.
            pair[0].velocity={.5,0,0};pair[1].velocity={-.5,0,0};
            assert(d.initialize(pairRig(mode,threshold),pair));
            auto step=d.advance(dt,air,zero);
            bool const snaps=mode!=Mode::Articulated && threshold==1.f;
            assert(step.steps==1 && step.broken==unsigned(snaps) && d.broken(0)==snaps);
            if(snaps) {
                auto e=d.breaks().front();
                assert(e.parent==1 && e.child==0 && e.position.sq()==0 && e.force==2. && e.torque==0.);
                assert(d.pose(0)->position.x>.51);
            } else assert(d.pose(0)->position.x==.5);
            assert(d.advance(dt*5,air,zero).broken==0 && d.breaks().empty());
        }
    }
    Seed spin[2]{};
    spin[0].rotation=turn({1,0,0},2.);
    spin[0].angular={10,0,0};
    assert(d.initialize(pairRig(Mode::Breakable,1,true),spin));
    assert(d.advance(dt,air,zero).broken==1);
    assert(d.breaks()[0].force==0. && d.breaks()[0].torque>1.);
}
static void angular() {
    Dynamics d;
    for(Vec axis:{Vec{1,0,0},Vec{-1,0,0},Vec{0,.6,.8},Vec{0,0,1}}) {
        for(double angle:{1.,2.1,std::numbers::pi}) {
            Seed pair[2]{};
            pair[0].rotation=turn(axis,angle);
            assert(d.initialize(pairRig(Mode::Articulated,1.f,true),pair));
            auto bend=[&] {
                auto q=dynamics::product(dynamics::inverse(d.pose(1)->rotation),d.pose(0)->rotation);
                return 2.*std::atan2(std::sqrt(q.v.sq()),std::abs(q.w));
            };
            d.advance(dt,air,zero);
            if(angle>2.) assert(bend()>1.57 && bend()<angle);
            for(int i=0;i<8;++i) assert(d.advance(.25,air,zero).steps==10);
            // With no drag or ground there is no stop inside the free cone.
            if(angle>2.) assert(bend()<1.57);
            else assert(std::abs(bend()-angle)<1.e-9);
        }
    }
}
static void surfaces() {
    Dynamics d;
    Field floor;
    floor.blocks.push_back({{-5,-1,-5},{5,0,5}});
    floor.blocks.push_back({{0,0,-5},{5,.5,5}});
    for(double x:{-1.,1.,1.}) {
        Seed single[]{{{x,3,0},{.5,.5,.5},{0,-40,0}}};
        assert(d.initialize(one(),single));
        auto const y=x<0?.25:.75;
        unsigned contacts=0;
        for(int i=0;i<240;++i) {
            auto stats=d.advance(dt,floor);
            assert(stats.steps==1 && d.pose(0)->position.y>=y-.002);
            contacts+=stats.contacts;
        }
        assert(contacts>200 && std::abs(d.pose(0)->position.y-y)<.002);
        std::reverse(floor.blocks.begin(),floor.blocks.end());
    }
    Field slope;
    slope.slope=Plane{{-.6,.8,0},0};
    Seed inclined[1]{};
    inclined[0].rotation=turn({0,0,1},std::atan2(.6,.8));
    inclined[0].position=slope.slope->normal*.5;
    assert(d.initialize(one(),inclined));
    for(int i=0;i<800;++i) assert(d.advance(dt,slope).contacts);
    assert((d.pose(0)->position-inclined[0].position).sq()<1.e-5);
    Field pool;
    pool.wet=true;
    Seed single[1]{};
    assert(d.initialize(one(),single));
    assert(d.advance(dt,pool).steps==1);
    assert(std::abs(d.pose(0)->position.y-2*dt*dt*(1.-2.355*dt))<1.e-12);
}
static void stability() {
    Field floor;
    floor.blocks.push_back({{-32,-1,-32},{32,0,32}});
    Part parts[6]{};
    Seed seeds[6]{};
    Connection edges[5]{};
    for(size_t i=0;i<6;++i) {
        Vec const p{.5*double(i),3.,.3};
        parts[i]={p-Vec{.25,0,0},p};
        seeds[i]={p,{.5,.25,.25},{.1,.1,0},{0,0,i==0?4.:-1.}};
        if(i) edges[i-1]={i,i-1};
    }
    auto rig=load(parts,edges).value();
    Dynamics d;
    assert(d.initialize(rig,seeds));
    assert(d.impulse(1,{0,0,.002},{.1,0,0}));
    double worst=0,rest=0;
    for(unsigned i=0;i<1200;++i) {
        auto stats=d.advance(dt,floor);
        assert(stats.steps==1 && !stats.broken);
        for(auto const& j:rig.joints) {
            auto const a=*d.pose(j.parent),b=*d.pose(j.child);
            assert(b.position.valid() && b.position.y>.1 && b.position.y<4.);
            double const gap=std::sqrt(((a.position+a.rotation.apply(j.parentAnchor))-
                                        (b.position+b.rotation.apply(j.childAnchor))).sq());
            worst=std::max(worst,gap);
            if(i>1000) rest=std::max(rest,gap);
        }
    }
    std::fprintf(stderr,"six-body 30 s anchor gap peak %.8f final 5 s %.8f\n",worst,rest);
    assert(worst<.04 && rest<.002);
}
static void edges() {
    Dynamics d;
    Seed pair[2]{{{.5,0,0}},{{-.5,0,0}}};
    assert(d.initialize(pairRig(),pair));
    Field missing;
    missing.fail=2;
    assert(d.advance(.1,missing).unavailable==1 && d.pose(0)->position.y==0.);
    assert(d.advance(0.,air).steps==0);
    missing.slope=Plane{{},0};
    assert(d.advance(dt,missing).invalid==1);
    missing.slope.reset();
    missing.blocks.resize(129);
    assert(d.advance(dt,missing).overflow==1);
    auto nan=std::numeric_limits<double>::quiet_NaN();
    assert(d.advance(nan,air).invalid && d.advance(-.1,air).invalid);
    assert(!d.impulse(2,{}) && !d.impulse(0,{0,nan,0}) && !d.pose(2) && !d.pose(0,nan));
    pair[0].size.x=0;
    assert(!d.initialize(pairRig(),pair) && d.pose(0)->position.x==.5);
    pair[0].size.x=1;
    auto malformed=pairRig();
    malformed.joints[0].child=malformed.joints[0].parent;
    assert(!d.initialize(malformed,pair));
    malformed=pairRig();
    malformed.limits.swing1=1.;
    assert(!d.initialize(malformed,pair));
    pair[0].rotation={{},0};
    assert(!d.initialize(pairRig(),pair));
    assert(d.advance(10.,air).steps==10);
    Part parts[2]{};
    parts[0].offset={.2,0,0};
    Connection links[]{{0,1,true,true}};
    pair[1].angular={0,0,3};
    assert(d.initialize(load(parts,links).value(),pair));
    assert(!d.impulse(0,{}) && d.advance(dt*1.5,air).steps==1 && std::abs(d.partial()-.5)<1.e-12);
    auto child=d.pose(0,.5).value(),root=d.pose(1,.5).value();
    assert((child.position-root.position-root.rotation.apply({.2,0,0})).sq()<1.e-15);
    assert(child.position.y>root.position.y && root.position.y<0.);
}
static void frameInterpolation() {
    Seed seed[]{{{0,0,0},{1,1,1},{1,0,0}}};
    Dynamics d;
    assert(d.initialize(one(),seed));
    for(int i=0;i<4;++i) {
        assert(d.advance(.05,air,zero,true).steps==2);
        for(double t:{0.,.25,.5,.75,1.})
            assert(std::abs(d.pose(0,t)->position.x-(i+t)*.05)<1.e-9);
    }
}
int main() {
    frameInterpolation();
    thresholds();angular();surfaces();stability();edges();
    std::puts("ragdoll dynamics passed");
}
