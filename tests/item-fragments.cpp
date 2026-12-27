#include "ItemFragments.h"
#include <cassert>
#include <cstdio>
#include <limits>

namespace it=physics_pro::item_fragments;
using it::Vec;
using it::Burst;
using it::Broken;
using it::Hand;
static bool near(Vec a,Vec b) {return (a-b).sq()<1.e-12;}
static float mid() {return .5f;}
static constexpr it::Atlas atlas{.25f,.5f,.5f,1.f,12};

static void bites() {
    unsigned total=0;
    for(int i=32;i>0;--i) total+=it::useCount(32,i);
    assert(total==30 && it::completionCount()==16 && !it::completionCount(false));
    assert(!it::useCount(32,28) && it::useCount(32,24)==5 && !it::useCount(32,24,false));
    assert(!it::useCount(0,0) && !it::useCount(8,-1));
    Burst b;
    it::Bite mouth{{10,20,30},{10,20,30},0,0,5};
    assert(b.eat(mouth,atlas,mid));
    assert(b.particles().size()==10);
    auto p=b.particles()[0];
    assert(near(p.seed.position,{10,19.4,30.6}) && near(p.seed.velocity,{0,3.925,0}));
    assert(near(p.seed.size,{.07,.07,.07}) && near(p.seed.angular,{2,2,2}));
    assert(p.u==.34375f && p.v==.6875f && p.remaining==1.6f);
    mouth.yawDegrees=90;
    mouth.sourceCount=it::completionCount();
    assert(b.eat(mouth,atlas,mid) && b.particles().size()==32);
    assert(near(b.particles()[0].seed.position,{9.4,19.4,30}));
    mouth.pitchDegrees=90;
    assert(b.eat(mouth,atlas,mid));
    assert(near(b.particles()[0].seed.position,{10.6,19.4,30}));
    assert(near(b.particles()[0].seed.velocity,{-2.25,1,0}));
    mouth.camera.x=106;
    assert(!b.eat(mouth,atlas,mid)); // strict eye-camera range
    mouth.camera.x=105.99;
    assert(b.eat(mouth,atlas,mid));
    it::Settings cfg;
    cfg.eating=false;
    assert(!b.eat(mouth,atlas,mid,cfg));
    cfg.eating=true;cfg.budget=31;
    assert(!b.eat(mouth,atlas,mid,cfg) && b.particles().size()==32);
    assert(!b.eat(mouth,atlas,[]{return 1.f;}));
}
static void shatter() {
    uint8_t pixels[]{255,0,1,0,128,255};
    Broken item{Hand::Main,true,true,3,2,pixels,{{1,2,3},{},{2,.5,1}}};
    Burst b;
    assert(b.shatter(item,atlas,mid));
    assert(b.particles().size()==4);
    auto p=b.particles();
    assert(near(p[0].seed.position,{1.+1./3.,2.375,3.5}));
    assert(near(p[1].seed.position,{2,2.125,3.5}));
    assert(near(p[2].seed.position,{1.+5./3.,2.375,3.5}));
    assert(near(p[3].seed.position,{1.+5./3.,2.125,3.5}));
    assert(std::abs(p[0].u-(.25+.25/6.))<1.e-6 && p[0].v==.625f);
    assert(near(p[1].seed.size,{4./9.,1./9.,1./24.}));
    for(auto const& f:p) assert(near(f.seed.velocity,{}) && near(f.seed.angular,{2,2,2}));
    item.hand=Hand::Off;
    item.transform.rotation={{0,1,0},0};
    assert(b.shatter(item,atlas,[]{return 0.f;}));
    assert(near(b.particles()[0].seed.position,{1.-1./3.,2.375,2.5}));
    assert(near(b.particles()[0].seed.velocity,{-1,-1.6,-1}));
    item.localPlayer=false;
    assert(!b.shatter(item,atlas,mid));
    item.localPlayer=true;item.firstPerson=false;
    assert(!b.shatter(item,atlas,mid));
    item.firstPerson=true;item.hand=Hand::None;
    assert(!b.shatter(item,atlas,mid));
    item.hand=Hand::Main;
    it::Settings cfg;
    cfg.itemBreak=false;
    assert(!b.shatter(item,atlas,mid,cfg));
    cfg.itemBreak=true;cfg.budget=3;
    assert(!b.shatter(item,atlas,mid,cfg));
    item.width=33;
    assert(!b.shatter(item,atlas,mid));
    item.width=2;
    assert(!b.shatter(item,atlas,mid));
    item.width=3;
    for(auto& a:pixels) a=0;
    assert(!b.shatter(item,atlas,mid));
    assert(b.particles().size()==4);
}
static void motion() {
    uint8_t pixels[]{255};
    Broken item{Hand::Main,true,true,1,1,pixels,{}};
    Burst b;
    assert(b.shatter(item,atlas,[]{return 0.f;}));
    physics_pro::debris::Air air;
    assert(b.advance(.05,air,{{},{}}).steps==2);
    unsigned count=0;
    physics_pro::ragdoll::mesh::Vertex a,c;
    assert(b.draw(.5,[&](auto const& t,Vec tint,float alpha) {
        assert(t.texture==12 && t.source==0 && tint.x==1 && alpha==1);
        for(auto const& v:t.vertices) assert(v.u==.375f && v.v==.75f && std::abs(v.normal.sq()-1.)<1.e-7);
        if(!(count%2)) {a=t.vertices[0];c=t.vertices[2];}
        else {
            assert(near(a.position,t.vertices[0].position) && near(c.position,t.vertices[1].position));
            if(count==1) assert(near((a.position+c.position)*.5,{.475-.3,.46,.475}));
        }
        ++count;
    }));
    assert(count==12);
    assert(b.advance(.25,air).steps==10);
    assert(b.advance(.2,air).steps==8 && b.expired());
    assert(b.draw(1.,[](auto const&,Vec,float){assert(false);}));
}
struct Missing {
    unsigned reads{};
    template<class F> bool visit(physics_pro::debris::Bounds,F&&) {return ++reads<=256;}
};
static void paging() {
    std::array<uint8_t,1024> pixels;
    pixels.fill(1);
    Broken item{Hand::Main,true,true,32,32,pixels,{}};
    Burst b;
    assert(b.shatter(item,{},mid) && b.particles().size()==1024);
    size_t count=0;
    assert(b.draw(1.,[&](auto const& t,Vec,float){assert(t.source==count/12);++count;}));
    assert(count==12288);
    physics_pro::debris::Air air;
    assert(b.advance(.025,air).steps==1);
    Missing missing;
    assert(b.advance(.025,missing).unavailable && missing.reads==257 && b.expired());
    assert(b.shatter(item,{},mid));
    assert(b.advance(std::numeric_limits<double>::quiet_NaN(),air).invalid && b.expired());
}
int main() {
    bites();shatter();motion();paging();
    std::puts("item fragments passed: timing, mouth pose, break mask, hand transform, UV, lifetime and full 32x32");
}
