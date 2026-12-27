#include "BlockDebrisGrab.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::debris;
int main() {
    grab::View camera{{21000000.,55.,-24000000.},{0,0,3},{0,1,0}};
    std::array<Body,2> bodies{};
    for(size_t i=0;i<bodies.size();++i) {
        auto& b=bodies[i];
        b.id=i+1;b.life=4;b.size={1,1,1};b.shape=b.collision=mesh::cube();
        b.position=camera.eye+Vec{0,0,i?2.:4.};
    }
    grab::Hand hand;
    constexpr double clear=std::numeric_limits<double>::infinity();
    assert(!hand.update(true,camera,bodies,1.5));
    assert(!hand.update(true,camera,bodies,clear));
    assert(!hand.update(false,camera,bodies,clear));
    auto p=hand.update(true,camera,bodies,clear);
    assert(p && p->id==2 && p->localAnchor.z==-.5 && (p->handAnchor-p->worldAnchor).sq()==0);
    camera.forward={-1,0,0};
    auto moved=hand.update(true,camera,bodies,.2);
    assert(moved && moved->handAnchor.x==camera.eye.x-1.5 && moved->worldAnchor.z==camera.eye.z+1.5);
    hand.cancel();
    assert(!hand.update(true,camera,bodies,clear));
    hand.reset();
    camera.forward={0,0,1};
    bodies[1].position.z+=5;
    bodies[0].position.z+=1.5;
    auto edge=hand.update(true,camera,bodies,clear);
    assert(edge && edge->id==1 && edge->localAnchor.z==-.5);
    assert(!hand.update(true,camera,{&bodies[1],1},clear));
    hand.reset();
    bodies[0].position.z+=.001;
    assert(!hand.update(true,camera,bodies,clear));
    hand.reset();
    bodies[0].position=camera.eye;
    bodies[0].rotation.advance({0,1,0},.3);
    auto inside=hand.update(true,camera,bodies,clear);
    assert(inside && inside->localAnchor.sq()==0);
    camera.up=camera.forward;
    assert(!hand.update(true,camera,bodies,clear));
    std::puts("Grab range, occlusion, anchors, camera motion, release, lost body and cancel passed.");
}
