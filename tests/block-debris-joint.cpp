#include "BlockDebrisJoint.h"
#include "BlockDebrisContacts.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::debris;
struct Scene {
    bool loaded=true;
    template<class F> bool visit(Bounds,F&& f) {
        f(Bounds{{-.5,1,2.5},{.5,2.4,3}});
        f(Bounds{{-.5,1,4},{.5,4,5}});
        return loaded;
    }
};
struct Backend {
    std::optional<std::string> hit(Body const&) {return "event";}
    bool play(std::string const&,sound::Cue const&) {return true;}
};
int main() {
    constexpr double dt=.025;
    assert(grab::servo(1000,0,.1,dt,{})==.5);
    assert(grab::servo(-1000,0,.1,dt,{})==-.5);
    World world;
    world.config.dimension[0].gravity={};
    Body body;
    body.name="minecraft:dirt";body.size={1,1,1};body.life=20;
    body.position={0,2,3};body.uvSize=.25;body.mode=Mode::Particles;
    assert(world.admitParticle(body));
    grab::WithGrab<sound::Feedback<Backend>> events;
    auto& grip=events.joint;
    grab::View eye{{0,2,0},{0,0,1},{0,1,0}};
    Scene wall;
    assert(grab::wallDistance(wall,eye)==2.5);
    assert(grab::wallDistance(wall,{{0,3,0},eye.forward,eye.up})==4);
    assert(grab::wallDistance(wall,{{0,2,3.5},{0,0,-1},eye.up})==.5);
    assert(std::isinf(grab::wallDistance(wall,{{1,2,0},eye.forward,eye.up})));
    wall.loaded=false;
    assert(grab::wallDistance(wall,eye)==0);
    auto update=[&](bool down,double obstruction=6.) {
        return grip.update(down,eye,world.bodies(),obstruction);
    };
    Air air;
    auto step=[&](){world.advance(dt,0,air,[](Impact){},&events);};
    assert(!update(true,2.5));
    assert(!update(true));
    assert(!update(false));
    assert(update(true));
    step();
    assert(world.bodies().front().velocity.sq()==0);
    eye.eye.x=1;
    assert(update(true));
    step();
    assert(std::abs(world.bodies()[0].velocity.x-.5)<1.e-12 &&
           std::abs(world.bodies()[0].position.x-.5*dt)<1.e-12);
    for(int i=0;i<150;++i) step();
    assert(std::abs(world.bodies()[0].position.x-1.)<1.e-5);
    eye.forward={1,0,0};
    assert(update(true));
    for(int i=0;i<190;++i) step();
    auto const& b=world.bodies()[0];
    assert((b.position-Vec{4,2,0}).sq()<1.e-9);
    assert((b.rotation.apply({0,0,1})-eye.forward).sq()<1.e-9);
    eye.forward={-1,0,0};
    assert(update(true));
    for(int i=0;i<220;++i) step();
    assert((b.position-Vec{-2,2,0}).sq()<1.e-9);
    assert((b.rotation.apply({0,0,1})-eye.forward).sq()<1.e-9);
    grip.cancel();
    assert(!update(true));
    assert(!update(false));
    assert(update(true));
    eye.eye.z=1;
    assert(update(true));
    step();
    auto speed=b.velocity;
    assert(!update(false));
    step();
    assert((speed-b.velocity).sq()==0);
    eye.eye.z=0;
    assert(update(true));
    world.clear();step();
    assert(!grip.id());
    std::puts("Blocked selection, spring cap, fixed step follow, quarter and half turn, cancel, release and body loss passed");
}
