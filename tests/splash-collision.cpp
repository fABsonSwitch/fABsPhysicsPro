#include "SplashCollision.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <map>
#include <string>

using namespace physics_pro;
namespace sc=physics_pro::spray;
static bool close(double a,double b) { return std::abs(a-b)<2.e-6; }

int main() {
    auto regular=splashStyle(SplashKind::Regular,1.f,[]{return .5f;},[](int n){return n-1;});
    auto small=splashStyle(SplashKind::Small,1.f,[]{return .5f;},[](int n){return n-1;});
    assert(regular.lifetime==sc::maxLife && small.lifetime==14);
    regular.gravity=small.gravity=1.f;
    Splash p{{0,.1,0},{.015,0,.01}};
    sc::Box floor[]{{{-2,-1,-2},{2,0,2}}};
    auto hit=sc::predict(p,regular,floor).value();
    assert(hit.changed && hit.ground==2 && !hit.stalled);
    assert(close(hit.position[2][1],-.1) && close(hit.position[2][0],.015*1.96));
    assert(hit.position[2]==hit.position[19]);
    auto free=sc::predict(p,regular,{}).value();
    assert(!free.changed);
    for(int tick=0;tick<=19;++tick) {
        auto distance=25.*(1.-std::pow(.96,tick));
        assert(close(free.position[tick][0],.015*distance));
        assert(close(free.position[tick][1],.96*distance-tick));
    }
    sc::Box wall[]{{{.5,-5,-5},{1,5,5}}};
    p.velocity={.6,.1,.02};
    auto side=sc::predict(p,regular,wall).value();
    assert(side.stopX==1 && !side.stopZ && !side.stalled && !side.ground);
    assert(close(side.position[19][0],.46) && side.position[19][2]>side.position[1][2]);
    p.velocity.x=-.6;
    sc::Box west[]{{{-1,-5,-5},{-.5,5,5}}};
    assert(close(sc::predict(p,regular,west)->position[19][0],-.46));
    sc::Box graze[]{{{.5,-5,.03},{1,5,5}}};
    p.velocity={.6,.1,0};
    assert(sc::predict(p,regular,graze)->changed && !sc::predict(p,small,graze)->changed);
    sc::Box corner[]{{{.4,-5,.4},{1,5,1}}};
    for(auto const v: {Vector{.5,.1,.5},Vector{.7,.1,.5},Vector{.5,.1,.7}}) {
        p.velocity=v;
        auto r=sc::predict(p,regular,corner).value();
        if(v.x>=v.z) assert(!r.stopX && r.stopZ==1 && close(r.position[1][2],.36));
        else assert(!r.stopZ && r.stopX==1 && close(r.position[1][0],.36));
    }
    p.velocity={.15,.2,.01};
    sc::Box roof[]{{{-2,.25,-2},{2,1,2}}};
    auto stall=sc::predict(p,regular,roof).value();
    assert(stall.stalled==2 && !stall.ground && close(stall.position[1][1],.07));
    assert(stall.position[2]==stall.position[19]);
    std::map<std::string,float> vars;
    auto set=[&](auto name,float value){vars[name]=value;};
    sc::bind(stall,regular,set);
    assert(vars.size()==24 && vars.at("variable.fpp_ctx")==2 && vars.at("variable.fpp_ctz")==2);
    assert(close(vars.at("variable.fpp_end"),.95) && close(vars.at("variable.fpp_cy19"),.07));
    sc::bind(hit,regular,set);
    assert(close(vars.at("variable.fpp_end"),.1));
    // Partial ceiling hit on the last upward step must not latch or reset Y speed.
    p.velocity={.01,.07,0};
    roof[0].low[1]=.195;
    auto skim=sc::predict(p,regular,roof).value();
    assert(!skim.stalled && close(skim.position[1][1],.015) && close(skim.position[2][1],.0038));
    assert(sc::sweep(p,regular)->low[1]<=p.position.y+skim.position[19][1]);
    p.velocity={100.,0,0};
    assert(!sc::predict(p,regular,wall)->changed);
    assert(!sc::predict(p,SplashStyle{},wall));
    int calls=0;
    auto read=[&](sc::Box bound,auto add){
        ++calls;
        assert(sc::valid(bound));
        return add(floor[0]);
    };
    sc::Batch batch;
    assert(!batch.forecast(p,regular,read) && !calls);
    p.velocity.x=std::numeric_limits<double>::quiet_NaN();
    assert(!sc::predict(p,regular,{}));
    p.velocity={.015,0,.01};
    for(int i=0;i<254;++i) {
        p.position.x=.001*i;
        assert(batch.forecast(p,regular,read)->ground==2);
    }
    assert(batch.forecast(p,regular,read)->ground==2);
    assert(!batch.forecast(p,regular,read) && calls==1);
    sc::Batch partial;
    auto reject=[&](sc::Box,auto add){++calls;add(floor[0]);return false;};
    for(int i=0;i<20;++i) {
        p.position.x=i*20.;
        assert(!partial.forecast(p,regular,reject));
    }
    assert(calls==9);
    sc::Batch saturated;
    auto packed=[&](sc::Box,auto add){for(int i=0;i<=sc::maxShapes;++i) add(floor[0]);return true;};
    assert(!saturated.forecast(p,regular,packed));
    assert(!saturated.forecast(p,regular,read) && calls==9);
    std::cout<<"Splash floor, wall, corner, ceiling, free flight, RP bindings and limits passed\n";
}
