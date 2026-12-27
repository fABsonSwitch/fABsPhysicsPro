#include "BlockDebrisGrabKey.h"
#include "BlockDebrisJoint.h"
#include "BlockDebrisWind.h"
#include <cassert>
#include <cstdio>

using namespace physics_pro;
using namespace physics_pro::debris;

struct OpenWind {
    uintptr_t dimension() const {return 1;}
    auto state() const {return std::optional{WeatherField{1.f,1.f,1.f,.25f,0}};}
    std::optional<WindColumn> column(int,int) const {return WindColumn{-64,320,0};}
    std::optional<WindBlock> cell(int,int y,int) const {
        return y<0 ? WindBlock{false,false,true} : WindBlock{true};
    }
    Vector direction(int,int,int) const {return {1.,0.,0.};}
};
struct Floor {
    template<class F> bool visit(Bounds,F&& f) {
        f(Bounds{{-5,-1,-5},{5,0,5}});
        return true;
    }
};

int main() {
    grab::Button key(71);
    key.allow(true);
    unsigned taps=0;
    for(int ms=0;ms<50;++ms) for(int duration=1;duration<50;++duration) {
        key.event(71,true,false);
        if(ms+duration<50) {
            key.event(71,false,false);
            auto const click=key.read();
            assert(click.held && click.tap && click.first);
            ++taps;
        } else {
            auto const click=key.read();
            assert(click.held && !click.tap && click.first);
            key.event(71,false,false);
        }
        assert(!key.read().held);
    }
    auto tap=[&] {key.event(71,true,false);key.event(71,false,false);};
    tap();key.event(27,true,false);
    assert(!key.read().held);
    tap();key.allow(false);key.allow(true);
    assert(!key.read().held);
    key.event(71,true,true);key.event(71,false,false);
    assert(!key.read().held);
    key.event(71,true,false);key.event(71,false,true);
    assert(!key.read().held);
    tap();tap();
    assert(key.read().tap && !key.read().held);
    // Grab a resting dirt cube from a low eye over its floor, with wind.
    Body cube;
    cube.name="minecraft:dirt";cube.mode=Mode::Blocky;cube.id=1;
    cube.size={1,1,1};cube.position={.5,.5,.5};
    cube.life=20;cube.sleeping=true;cube.still=12;
    cube.shape=cube.collision=mesh::cube();
    std::array<Body,1> bodies{cube};
    grab::WithGrab<> events;
    wind::Driver<OpenWind> forces(OpenWind{},events);
    auto& joint=events.joint;
    Floor floor;
    grab::View view{{.5,1.27,-2.5},{0.,-.77,3.},{0.,1.,0.}};
    uint64_t generation=0;
    auto sample=[&] {
        auto const press=key.read();
        if(press.generation!=generation) {
            generation=press.generation;
            joint.reset();
        }
        return joint.update(press.held,view,bodies,grab::wallDistance(floor,view));
    };
    tap();
    assert(sample() && joint.id()==1);
    forces.drive(bodies,.025);
    assert(!bodies[0].sleeping && forces.stats.woken==1 && forces.stats.applied==1);
    assert(!sample() && !joint.id());
    key.event(71,true,false);
    assert(sample());
    view.eye.y+=1.;
    assert(sample());
    forces.drive(bodies,.025);
    assert(bodies[0].velocity.y>0.);
    key.event(71,false,false);
    assert(!sample() && !joint.id());
    std::printf("2450 press timings (%u sub-tick taps), cancelled presses and resting dirt grab under wind passed\n",taps);
}
