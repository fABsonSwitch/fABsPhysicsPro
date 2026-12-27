#include "Rope.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>

namespace r=physics_pro::rope;
using r::Line;
using r::Kind;
using r::Vec;
using r::Endpoints;
static bool close(Vec a,Vec b,double eps=1.e-8) {return (a-b).sq()<eps*eps;}
static constexpr Endpoints ends{{0,0,0},{2,0,0}};

static void pins() {
    r::FishingView camera;
    assert(close(*r::fishingHand(camera),{-.35,-.45,.8}));
    camera.mainHandRod=false;
    assert(close(*r::fishingHand(camera),{.35,-.45,.8}));
    camera.scale=2;camera.rightMainArm=false;camera.crouching=true;camera.bodyYaw=90;
    assert(close(*r::fishingHand(camera),{-1.6,-1.0875,-.7}));
    camera.firstPerson=true;
    camera.fovDegrees=90;camera.aspect=1.;
    assert(close(*r::fishingHand(camera),{-.28,-.0533333333,.53333333},1.e-6));
    camera.swing=.25f;
    auto swing=r::fishingHand(camera);
    assert(swing && swing->y<-.3 && swing->x>-.1);
    camera.up=camera.left;
    assert(!r::fishingHand(camera));
    r::OceanOffsets water{.25,-.1};
    assert(std::abs(water.relative()-.35)<1.e-9);
    auto fish=r::fishingEndpoints({1,2,3},{1,1,1},{5,3,7},.25,water);
    assert(fish && close(fish->start,{1,2.25,3}) && close(fish->end,{2,1.65,2.5}));
    assert(!r::fishingEndpoints({},{},{},1.1));
    auto leash=r::leashEndpoints(ends,water);
    assert(close(leash.start,{0,.25,0}) && close(leash.end,{2,-.1,0}));
}
static void trajectory(Kind kind) {
    Line rope;
    bool const fishing=kind==Kind::Fishing;
    assert(!rope.step(ends));
    assert(rope.initialize(kind,ends));
    size_t const n=fishing?48:20;
    assert(rope.size()==n && rope.triangles()==n*10);
    assert(std::abs(rope.segmentLength()-(fishing?.25:.15))<1.e-12);
    assert(close(*rope.position(0),{-2./double(n),0,0},1.e-7));
    assert(!rope.position(n));
    assert(rope.step(ends));
    assert(close(*rope.position(0),ends.start) && close(*rope.position(n-1),ends.end));
    // Independent scalar implementation using direct world coordinates.
    auto oracle=fishing?Vec{.9583175737303715,.09872714788762882,0}:Vec{.9015750928277633,.03163542368317507,0};
    assert(close(*rope.position(n/2),oracle,1.e-10));
    for(int tick=2;tick<=5;++tick) assert(rope.step(ends));
    oracle=fishing?Vec{.9581140178799568,-.1808076205002439,0}:Vec{.9058529713154533,-.24721445055844257,0};
    assert(close(*rope.position(n/2),oracle,1.e-9));
    for(int tick=6;tick<=30;++tick) assert(rope.step(ends));
    oracle=fishing?Vec{.9572466832115629,-3.9520181154310823,0}:Vec{1.071543596312923,-1.0153162289839563,0};
    assert(close(*rope.position(n/2),oracle,1.e-6));
    auto old=*rope.position(n/2);
    Endpoints moved{{-.3,.1,1},{2.25,.1,1}};
    assert(rope.step(moved));
    assert(close(*rope.position(0),moved.start) && close(*rope.position(n-1),moved.end));
    assert(close(*rope.position(n/2,.5),(old+*rope.position(n/2))*.5));
    Endpoints render{{-.5,.1,1.2},{2.5,.1,1.2}};
    size_t count=0;
    assert(rope.draw(.5,render,[&](auto const& t,Vec rgb,float opacity) {
        assert(t.texture==88 && opacity==1.f);
        for(auto& v:t.vertices) {
            assert(v.position.valid() && v.u==.01f && v.v==.99f && close(v.normal,{0,1,0}));
        }
        auto const expected=fishing?Vec{}:(t.source%2?Vec{127,102,76}:Vec{89,71,53})*(1./255.);
        assert(close(rgb,expected));
        if(!count) assert(std::abs(std::sqrt((t.vertices[0].position-render.start).sq())-rope.radius())<1.e-8);
        if(count>=(n-1)*10) {
            if(count%2) assert(close(t.vertices[1].position,render.end));
            else assert(close(t.vertices[2].position,render.start));
        }
        ++count;
    },88) && count==n*10);
}
static void terrain() {
    r::Settings cfg;
    Line leash,fish;
    Endpoints straight{{0,0,0},{1.9,0,0}};
    cfg.leashLength=2.;
    r::Environment env;
    env.gravity={};
    assert(leash.initialize(Kind::Leash,straight,cfg));
    assert(fish.initialize(Kind::Fishing,straight,cfg));
    auto b=leash.queryBounds();
    assert(b && close(b->min,{-2,-1,-1}) && close(b->max,{3,2,2}));
    r::Box block{{-1,-1,-.02},{3,.8,.02}};
    env.world={&block,1};
    assert(leash.step(straight,env) && leash.contacts());
    assert(std::abs(std::abs(leash.position(9)->z)-.07)<1.e-6);
    block.min.z=-.3;block.max.z=.3;
    assert(fish.step(straight,env) && fish.contacts());
    assert(std::abs(fish.position(13)->y-.85)<1.e-6);
    assert(close(*fish.position(0),straight.start));
    Endpoints far{{0,0,0},{42,0,0}};
    assert(fish.initialize(Kind::Fishing,far) && !fish.queryBounds());
    assert(fish.step(far,env) && !fish.contacts());
    cfg.leashPhysics=false;
    assert(!leash.initialize(Kind::Leash,ends,cfg));
    cfg.fishingLineLength=30.01;
    assert(!fish.initialize(Kind::Fishing,ends,cfg));
    cfg.fishingLineLength=.1;
    assert(fish.initialize(Kind::Fishing,ends,cfg));
    assert(std::abs(fish.segmentLength()-.1/48)<1.e-12);
    cfg.fishingRodPhysics=false;
    assert(!fish.initialize(Kind::Fishing,ends,cfg));
    env.seconds=std::numeric_limits<double>::quiet_NaN();
    assert(!leash.step(ends,env));
    leash.clear();
    assert(!leash.queryBounds() && !leash.position(0));
}
static void motion() {
    Line rope;
    Endpoints vertical{{0,1,0},{0,-1,0}};
    assert(rope.initialize(Kind::Leash,vertical));
    assert(rope.draw(1.,vertical,[](auto const& tri,Vec,float){
        auto const& v=tri.vertices;
        assert((v[1].position-v[0].position).cross(v[2].position-v[0].position).sq()>1.e-24);
    }));
    assert(rope.initialize(Kind::Leash,{{},{}}) && rope.step({{}, {}}));
    r::Environment env;
    env.windDirection={1,0,0};env.windStrength=.5f;
    assert(rope.initialize(Kind::Fishing,ends));
    auto t=std::chrono::steady_clock::now();
    for(int i=0;i<1000;++i) {
        Endpoints moving{{0,1,0},{5.,1.,.8*std::sin(i*.1)}};
        assert(rope.step(moving,env));
    }
    double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/1000.;
    for(size_t i=0;i<rope.size();++i) assert(rope.position(i)->sq()<400.);
    std::printf("Fishing line: %.2f us/tick for 1000 moving ticks in air.\n",us);
}
int main() {
    pins();trajectory(Kind::Leash);trajectory(Kind::Fishing);terrain();motion();
    std::puts("Ropes passed: hand poses, endpoints, simulation, limits, contacts, wind, mesh and cleanup.");
}
