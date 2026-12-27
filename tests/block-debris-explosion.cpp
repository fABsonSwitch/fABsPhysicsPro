#include "BlockDebris.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::debris;
int main() {
    std::array<Body,6> bodies{};
    Vec const center{21000000.,70.,-24000000.};
    for(auto& body:bodies) {
        body.life=3;
        body.sleeping=true;
        body.still=13;
        body.position=center;
        body.velocity={1,2,3};
        body.angular={3,4,5};
    }
    bodies[1].position.x+=5;
    bodies[2].position.y-=3;
    bodies[3].position.z+=10;
    bodies[4].position.z-=10.01;
    bodies[5].life=0;
    BlastQueue queue;
    assert(queue.enqueue({center}));
    assert(queue.step(bodies).fired==0 && queue.size()==1);
    assert(queue.step(bodies).fired==0 && bodies[1].sleeping);
    assert(queue.enqueue({center}));
    auto r=queue.step(bodies);
    assert(r.fired==1 && r.affected==4 && queue.size()==1);
    assert(bodies[0].velocity.y==17 && bodies[0].velocity.valid());
    auto const direction=Vec{1,2,0}.unit();
    assert((bodies[1].velocity-(Vec{1,2,3}+direction*7.5)).sq()<1.e-12);
    assert(bodies[1].angular.y==4 && !bodies[1].sleeping && bodies[1].still==0);
    assert(bodies[2].velocity.y==12.5);
    assert(!bodies[3].sleeping && bodies[3].velocity.z==3);
    assert(bodies[4].sleeping && bodies[5].sleeping);
    assert(queue.step(bodies).fired==0);
    assert(queue.step(bodies).fired==1 && bodies[0].velocity.y==32);
    assert(!queue.enqueue({center,0.f}));
    assert(!queue.enqueue({{std::numeric_limits<double>::infinity(),0,0}}));
    for(int n=0;n<32;++n) assert(queue.enqueue({center}));
    assert(!queue.enqueue({center}));
    queue.clear();
    assert(queue.size()==0 && !queue.step(bodies).fired);
    World world;
    Air air;
    Break event{center,"minecraft:stone"};
    event.rule.mode=Mode::Blocky;
    assert(world.spawn({&event,1},center).spawned==1);
    assert(world.blasts.enqueue({center}));
    auto delay=world.advance(.05,0,air,[](Impact){});
    assert(delay.steps==2 && !delay.explosions && world.blasts.size()==1);
    auto fired=world.advance(.025,0,air,[](Impact){});
    assert(fired.explosions==1 && fired.blastBodies==1 && world.bodies()[0].velocity.y>0);
    assert(world.blasts.enqueue({center}));
    world.clear();
    assert(!world.blasts.size());
    std::puts("Blast delay, overlap, center, cutoff, additive velocity, wake and queue limits passed.");
}
