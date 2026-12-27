#include "ExplosionSpray.h"
#include <cassert>
#include <iostream>
#include <map>
#include <string>
using namespace physics_pro;
namespace b=physics_pro::blast;
int main() {
    int calls=0;
    auto rnd=[](){return .5f;};
    auto last=[](int bound){return bound-1;};
    auto first=[](int){return 0;};
    auto style=b::style(.5f,rnd,last);
    assert(style.lifetime==41 && style.gravity==.981f && style.collisionSize==.08f);
    assert(style.size==.75f && style.spin==0.f && std::abs(style.baseAlpha-.45f)<1.e-6f);
    assert(b::style(1.f,rnd,first).lifetime==25);
    auto air=[](Vector){return b::Cell::Air;};
    auto dry=[&](Splash){++calls;};
    assert(!b::generate({},air,rnd,dry).drops);
    assert(!b::generate({},[](Vector){return b::Cell::Water;},rnd,dry).drops);
    assert(!b::generate({},[](Vector p){return p.y>0?b::Cell::Solid:b::Cell::Water;},rnd,dry).drops);
    assert(calls==0);
    b::Reservoir<128> subset;
    auto read=[](Vector p){return p.y>=3?b::Cell::Air:b::Cell::Water;};
    auto stats=b::generate({},read,rnd,[&](Splash s){subset.add(s,last);});
    assert(stats.tested==200 && stats.escaped==200 && stats.drops==2000);
    assert(subset.selected().size()==128 && subset.seen==2000);
    auto const e=subset.selected().front();
    assert(e.kind==SplashKind::Regular && std::abs(e.position.y-3.2)<1.e-8);
    double const radius=.4+.6*std::sqrt(.5);
    assert(std::abs(e.velocity.x+.1*radius)<1.e-7 && std::abs(e.position.x+.1*radius)<1.e-7);
    assert(std::abs(e.velocity.y-(.52+.18*(.65+.55*std::sqrt(.5))))<1.e-7);
    auto path=b::forecast({e,style},{},read).value();
    assert(path.end<41 && path.end>19 && !path.contact);
    assert(e.position.y+path.offset[path.end][1]<3 && e.position.y+path.offset[path.end-1][1]>=3);
    auto free=b::forecast({e,style},{},air).value();
    assert(free.end==41 && !free.contact);
    double y=0,v=e.velocity.y;
    for(int t=1;t<=41;++t) {
        v-=.04*style.gravity;
        y+=v;v*=SplashStyle::friction;
        assert(std::abs(free.offset[t][1]-y)<1.e-10);
    }
    auto stalled=b::forecast({e,style},{},[](auto){return b::Cell::Unavailable;});
    assert(!stalled);
    spray::Box floor[]{{{-100,0,-100},{100,2,100}}};
    auto landing=b::forecast({e,style},floor,air).value();
    assert(landing.end>19 && landing.end<41 && landing.contact);
    assert(std::abs(e.position.y+landing.offset[landing.end][1]-2.)<1.e-6);
    spray::Box wall[]{{{-4,-20,-4},{-.8,20,4}}};
    auto flat=e;
    flat.velocity.z=0.;
    auto side=b::forecast({flat,style},wall,air).value();
    assert(side.tx<19 && side.tz==41 && side.contact && side.offset[41][0]==side.offset[side.tx][0]);
    assert(std::abs(side.offset[41][1]-free.offset[41][1])<1.e-6);
    std::map<std::string,float> vars;
    auto set=[&](char const* name,float a){vars[name]=a;};
    b::bind(path,41,set);
    assert(vars.size()==1 && vars.at("variable.fpp_end")==.05f*path.end);
    b::bind(side,41,set);
    assert(vars.size()==46 && vars.at("variable.fpp_cy41")==float(side.offset[41][1]) &&
           vars.at("variable.fpp_cy1")==float(side.offset[1][1]));
    std::cout<<"Explosion rays, 2000 droplets, reservoir, 41-tick motion, contact, dry and non-air expiry passed\n";
}
