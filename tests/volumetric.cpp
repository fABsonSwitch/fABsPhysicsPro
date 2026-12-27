#include "Smoke.h"
#include "VolumetricSmoke.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <limits>

using namespace physics_pro::smoke;
namespace vol=physics_pro::smoke::volume;
static bool close(double a,double b) {return std::abs(a-b)<1.e-6;}
struct Row {Particle p;uint8_t sky=15,block=9;float light=1;};
struct Scene {
    bool outside{};
    bool valid(Vec,double) const {return true;}
    bool open(Vec) const {return outside;}
    Vec wind(Vec) const {return {};}
    template<class T> bool visit(Bounds,T) const {return true;}
};
static void dynamics() {
    Domain d;
    d.settings.smokeMode="VOLUMETRIC";
    assert(d.settings.valid() && d.settings.runs(false) && !d.settings.runs(true));
    assert(d.settings.limit()==6000);
    Scene closed,open{true};
    Source s[]{{Kind::Other,{0,0,0}}};
    d.settings.particleLifetimeSmokeVolumetric=9;
    d.settings.particleLifetimeVarianceSmokeVolumetric=0;
    d.settings.particleDespawnTimeVarianceSmokeVolumetric=0;
    assert(d.tick(.05,{},false,s,closed)==1);
    auto const& p=d.particles().front();
    assert(close(p.life,8.95) && close(p.age,.05) && p.scale==1 && p.old.sq()==0);
    assert(d.tick(.05,{},false,{},open)==1 && close(p.life,1.975));
    assert(d.tick(.05,{},true,s,closed)==0);
    Source fireSource[]{{Kind::Fire,{0,0,0}}};
    d.settings.smokeFire=3;d.settings.smokeVolumeFire=0;
    assert(!d.tick(.05,{},false,fireSource,closed));
    d.settings.smokeFire=0;d.settings.smokeVolumeFire=1;
    assert(d.tick(.05,{},false,fireSource,closed)==2);
    d.settings.smokeVolumeQuality2=5;
    assert(!d.settings.valid());
    Vec pos{.5,1.03,.5},v{0,-1,0};
    assert(vol::pushOut(pos,v,Bounds{},.1));
    assert(close(v.y,.95) && close(pos.y,1.10001));
    assert(!vol::pushOut(pos,v,Bounds{},.1));
    pos={.5,.1,.5};v={0,1,0};
    assert(vol::pushOut(pos,v,Bounds{},.1) && close(v.y,-.95) && close(pos.y,-.10001));
}
int main() {
    dynamics();
    auto const neutral=vol::fireTint({1,1,1},0);
    assert(neutral.x==1 && neutral.y==1 && neutral.z==1);
    auto const warm=vol::fireTint({1,1,1},15);
    assert(warm.x==1 && close(warm.y,1.-.33*.6*225./256.) && close(warm.z,1.-.6*.6*225./256.));
    auto const clear=vol::blendAlpha(.2,false);
    assert(clear==.2 && vol::blendAlpha(1,true)==1 && vol::blendAlpha(0,true)==0);
    assert(close((1.-vol::blendAlpha(.2,true))*(1.-vol::blendAlpha(.5,true)),1.-vol::blendAlpha(.6,true)));
    vol::Sample lit{};
    lit.tint={.2*.9*(.78+1.1),0,0};
    for(auto eye:{vol::lightDirection(),vol::lightDirection()*-1.,Vec{1,0,0}})
        assert(close(vol::tint(lit,eye).x,.3384));
    assert(vol::fade(-1)==0 && vol::fade(2)==1 && close(vol::fade(1),.185));
    assert(vol::deposit(100,0)==100 && vol::deposit(100,1)==14 && !vol::deposit(100,1.001));
    assert(close(vol::extinction(510,.9f),9));
    assert(vol::tile(0)==0 && vol::tile(1)==15);
    vol::Options cfg;
    assert(cfg.validVolume() && cfg.downsample()==4 && cfg.smokeVolumeShadow);
    Row r{};
    r.p.scale=1;r.p.life=10;r.p.age=2;r.p.id=17;
    auto puff=vol::describe(r,cfg,.9f);
    assert(close(puff.radius,.85*.95));
    assert(puff.density>=56.1*.65*.9*.9 && puff.density<=56.1*1.35*.9*.9);
    r.p.average=7;
    assert(close(vol::describe(r,cfg,.9f).radius,.85*1.05));
    r.p.old={-.1,0,0};
    std::vector<Row> rows{r};
    std::vector<vol::Sample> a,b;
    vol::Field field;
    unsigned last=0;
    for(int i=0;i<=4;++i) {
        cfg.smokeVolumeQuality2=i;
        auto s=field.prepare(a,rows,cfg,.9f);
        assert(cfg.downsample()==(16>>i) && s.seen==1 && !s.retries && !a.empty() && a.size()>=last);
        assert(s.shadows<=16*a.size() && s.shadows>0);
        last=unsigned(a.size());
    }
    cfg.smokeVolumeShadow=false;
    assert(!field.prepare(b,rows,cfg,.9f).shadows && b.size()==a.size());
    for(size_t i=0;i<a.size();++i) {
        assert(a[i].alpha==b[i].alpha && a[i].tint.x<b[i].tint.x);
        assert(close(a[i].point.x-a[i].previous.x,.1) && a[i].sky==15 && a[i].block==9);
        assert(vol::tint(a[i],{0,0,1}).valid());
    }
    rows[0].light=.25f;
    field.prepare(a,rows,cfg,.9f);
    assert(a.size()==b.size() && close(a[0].tint.x,b[0].tint.x));
    cfg.smokeVolumeBaseScale=0;field.prepare(b,rows,cfg,.9f);assert(b.empty());
    cfg={};field.prepare(b,rows,cfg,0);assert(b.empty());
    rows.assign(24,r);
    auto const dense=field.prepare(b,rows,cfg,2.f);
    assert(dense.saturated>0);
    rows.clear();
    for(unsigned i=0;i<80;++i) {
        r.p.id=i;
        r.p.p={.23*(i%5),.33*((i/5)%8),.4*(i/40)};
        r.p.old=r.p.p;
        rows.push_back(r);
    }
    auto start=std::chrono::steady_clock::now();
    vol::Stats stats;
    for(int pass=0;pass<100;++pass) stats=field.prepare(a,rows,cfg,.9f);
    auto const ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/100;
    assert(!a.empty() && !stats.compact);
    std::cout<<"80-puff field "<<a.size()<<" samples, "<<ms<<" ms per tick\n";
    rows.clear();
    for(unsigned i=0;i<6000;++i) {
        r.p.id=i;
        r.p.p={double((i%100)*3),64.,double((i/100)*3)};
        r.p.old=r.p.p;
        rows.push_back(r);
    }
    start=std::chrono::steady_clock::now();
    stats=field.prepare(a,rows,cfg,.9f);
    auto const full=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    assert(stats.compact==4096 && a.size()<=4096 && !a.empty());
    assert(a.front().point.x<3. && a.back().point.z>172.);
    assert(stats.visits<=5*(65537+6000) && stats.shadows<=65536);
    std::cout<<"6000 dispersed puffs "<<a.size()<<" samples, "<<full<<" ms. Volume limits, optics and collisions passed\n";
}
