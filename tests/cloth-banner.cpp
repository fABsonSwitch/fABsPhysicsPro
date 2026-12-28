#include "ClothBanner.h"
#include "PhysicsJobs.h"
#include <cassert>
#include <cstdio>
#include <limits>
namespace b=physics_pro::cloth::banner;
namespace c=physics_pro::cloth;
using c::Vec;
using b::Mount;
static bool near(Vec a,Vec d,double e=1.e-8){return (a-d).sq()<e*e;}
static void shape() {
    auto m=b::makePattern();
    assert(m && m->nodes().size()==153 && m->faces().size()==128 && m->sticks()==536);
    for(size_t i=0;i<153;++i) assert(m->nodes()[i].locked()==(i<9));
    b::Placement at{};
    assert(b::active(at,{47.999,0,0}) && !b::active(at,{48,0,0}) && !b::active(at,{-47.01,0,0}));
    assert(!b::active(at,{0,0,0},48,false));
    b::Banner flag;
    assert(!flag.initialize({0,0,0,Mount::Standing,16}));
    assert(flag.initialize(at));
    assert(near(*flag.position(8)-*flag.position(0),{.80000004,0,0}));
    assert(std::abs(std::sqrt((*flag.position(144)-*flag.position(0)).sq())-1.60000008)<1.e-8);
    assert(flag.position(0)->y>1.8 && flag.position(144)->y<.25);
    assert(flag.initialize({0,0,0,Mount::Standing,4}));
    assert(near(*flag.position(8)-*flag.position(0),{0,0,.80000004}));
    assert(near(b::support({0,0,0,Mount::South}).origin,{.5,-.4791666716337204,.0625}));
    assert(near(b::support({0,0,0,Mount::North}).origin,{.5,-.4791666716337204,.9375}));
    assert(near(b::support({0,0,0,Mount::West}).origin,{.9375,-.4791666716337204,.5}));
    assert(near(b::support({0,0,0,Mount::East}).origin,{.0625,-.4791666716337204,.5}));
}
static void motion() {
    physics_pro::WindNoise noise(88);
    auto const p=Vec{1,2,3};
    assert(!b::gust(noise,p,150,.0001f).sq());
    auto const a=b::gust(noise,p,150,.3f);
    assert(a.sq()>0 && near(a,b::gust(noise,p,150,.9f)) && !near(a,b::gust(noise,p,151,.3f)));
    b::Banner flag;
    assert(flag.initialize({0,0,0}));
    auto initial=*flag.position(0),bottom=*flag.position(148);
    b::Environment frame{};
    frame.windStrength=.4f;
    frame.windDirection={1,0,0};
    for(int i=0;i<24;++i) {
        frame.gameTime=i;
        assert(flag.step(frame,noise));
        assert(flag.stats().iterations==25 && near(*flag.position(0),initial));
    }
    assert(!near(*flag.position(148),bottom));
    assert(flag.initialize({0,0,0,Mount::South}));
    auto point=*flag.position(148);
    c::Pose player{point};
    c::Collider body{player,player,{{-.1,-.1,-.1},{.1,.1,.1}}};
    frame.parts={&body,1};frame.nearestPlayer=point;
    frame.windStrength=0;
    assert(flag.step(frame,noise) && flag.stats().bodyContacts);
    assert(!c::detail::inside(*flag.position(148)-point,c::detail::expand(body.localBox,.17499)));
    frame.nearestPlayer=Vec{20,0,0};
    assert(flag.initialize({0,0,0,Mount::South}));
    c::Box block{point-Vec{.05,.05,.05},point+Vec{.05,.05,.05}};
    frame.world={&block,1};
    assert(flag.step(frame,noise) && flag.stats().worldContacts>0);
    assert(!c::detail::inside(*flag.position(148),c::detail::expand(block,.049999)));
    frame.windStrength=std::numeric_limits<float>::quiet_NaN();
    assert(!flag.step(frame,noise));
}
static void layers() {
    b::Banner flag;
    assert(flag.initialize({-4,77,104}));
    std::array<b::Layer,20> layers{};
    for(unsigned i=0;i<layers.size();++i) layers[i]={30+i,{1,.5,0},.25f,.5f,.5f,1.f};
    auto draw=[&](bool smooth) {
        unsigned n=0;
        bool result=flag.draw(.25,layers,[&](auto const& t,Vec tint,float alpha){
            assert(t.material==n/256 && t.texture==30+t.material && near(tint,{1,.5,0}) && alpha==1.f);
            for(auto const& v:t.vertices) {
                assert(v.u>=.25390625 && v.u<=.33203125 && v.v>=.5078125 && v.v<=.8203125);
                assert(std::abs(v.normal.sq()-1.)<1.e-7);
            }
            ++n;
        },smooth);
        return result?n:0;
    };
    assert(draw(true)==17*256 && draw(false)==17*256);
    layers[2].u1=0;
    assert(!draw(false));
}
static void parallelMotion() {
    constexpr unsigned count=12;
    std::array<b::Banner,count> serial,parallel;
    physics_pro::WindNoise const noise(88);
    for(unsigned i=0;i<count;++i) {
        b::Placement at{int(i)*2,75,34};
        assert(serial[i].initialize(at) && parallel[i].initialize(at));
    }
    for(int tick=0;tick<60;++tick) {
        b::Environment env{};
        env.gameTime=tick;
        env.windStrength=.45f;
        env.windDirection={1,0,0};
        for(auto& flag:serial) assert(flag.step(env,noise));
        physics_pro::jobs::clothBatch(count,tick%5,[&](unsigned i){
            assert(parallel[i].step(env,noise));
        });
        for(unsigned i=0;i<count;++i) for(unsigned j=0;j<153;++j)
            assert((*serial[i].position(j)-*parallel[i].position(j)).sq()==0);
    }
    std::puts("12 banners x 60 ticks x 153 matching nodes with live worker changes.");
}
int main(){
    shape();motion();layers();parallelMotion();
    std::puts("Banners passed: 153 points, 536 sticks, standing/wall, wind, collisions, 17 layers.");
}
