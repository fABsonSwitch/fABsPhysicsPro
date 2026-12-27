#include "Smoke.h"
#include <cassert>
#include <iostream>
#include <limits>
using namespace physics_pro::smoke;

struct Scene {
    bool outside{},allowed=true;
    Vec breeze{};
    bool valid(Vec,double) const {return allowed;}
    bool open(Vec) const {return outside;}
    Vec wind(Vec) const {return breeze;}
    template<class Visit> bool visit(Bounds,Visit) const {return true;}
};

static void pixelSources() {
    Scene room;
    for(auto kind:{Kind::Fire,Kind::SoulFire,Kind::Campfire,Kind::SoulCampfire,Kind::Blaze,Kind::Other}) {
        Source source[]{{kind,{0,1,0}}};
        Domain sim;
        auto& s=sim.settings;
        s.smokeFire=s.smokeCampfire=s.smokeBlaze=s.smokeOther=0;
        s.particleLifetimeSmoke=4;
        s.particleLifetimeVarianceSmoke=0;
        assert(sim.tick(.05,{},false,source,room)==0);
        if(fire(kind)) s.smokeFire=3;
        else if(camp(kind)) s.smokeCampfire=1;
        else if(kind==Kind::Blaze) s.smokeBlaze=1;
        else s.smokeOther=1;
        assert(sim.tick(.05,{},false,source,room)==1);
        auto p=sim.particles().front();
        assert(std::abs(p.life+p.age-2.2)<1e-5);
        p.age=.55f;p.average=1;
        s.smokeColorGreen=1;s.smokeDenseColorGreen=.6f;
        s.smokeDensity=1;
        auto normal=appearance(p,s,0);
        assert(normal.alpha>0 && normal.color.y==1);
        s.smokeDensity=.5f;
        assert(appearance(p,s,0).alpha==normal.alpha*.5f);
        p.average=20;
        assert(std::abs(appearance(p,s,0).color.y-.6)<1e-6);
        int ticks=1;
        while(ticks<85 && sim.tick(.05,{},false,{},room)) ++ticks;
        assert(ticks>=78 && ticks<=81);
    }
    std::cout<<"Six pixel smoke sources, colour, density and four-second expiry passed\n";
}

int main() {
    pixelSources();
    Settings cfg;
    assert(cfg.valid() && cfg.limit()==4096 && cfg.enabled(false) && !cfg.enabled(true));
    cfg.smokeInNether=true;assert(cfg.enabled(true));
    cfg.smokeMode="VOLUMETRIC";assert(!cfg.enabled(false));
    cfg.smokeDensity=std::numeric_limits<float>::quiet_NaN();assert(!cfg.valid());
    assert(identify("minecraft:fire")==Kind::Fire && identify("soul_fire")==Kind::SoulFire);
    assert(identify("minecraft:soul_campfire")==Kind::SoulCampfire && identify("campfire",true)==Kind::None);
    assert(identify("custom:fire")==Kind::None && identify("minecraft:smoker")==Kind::None);
    assert(std::abs(fireChance(.3f)-2./11.)<1.e-6 && fireChance(3)==1 && fireChance(0)==0);
    Settings campSettings;
    campSettings.smokePhysicsRange=2;
    assert(ownsCampfire(Kind::Campfire,{0,1,0},{},campSettings,false));
    assert(ownsCampfire(Kind::SoulCampfire,{0,1,0},{},campSettings,false));
    assert(!ownsCampfire(Kind::Campfire,{0,2,0},{},campSettings,false));
    assert(!ownsCampfire(Kind::Fire,{0,1,0},{},campSettings,false));
    assert(!ownsCampfire(Kind::Campfire,{0,1,0},{},campSettings,true));
    campSettings.smokeMode="VOLUMETRIC";
    assert(ownsCampfire(Kind::Campfire,{0,1,0},{},campSettings,false));
    campSettings.smokeCampfire=0;
    assert(!ownsCampfire(Kind::Campfire,{0,1,0},{},campSettings,false));
    Vec p{0,0,0},v{0,8,0};
    assert(displace(p,.1,v,.025,[](Bounds,auto emit){
        emit(Bounds{{-1,.25,-1},{1,.30,1}});return true;
    }));
    assert(std::abs(p.y-.15)<1.e-8 && v.y==0);
    assert(coversSource({-805,119,-4588},{-804.5,120,-4587.5},.3,.5));
    assert(!coversSource({-805,119,-4588},{-803.5,120,-4587.5},.3,.5));
    assert(!coversSource({},{.5,2,.5},.04,.5));
    assert(!coversSource({},{.5,4,.5},.5,.5));
    assert(!coversSource({},{.5,1,.5},.5,.04));
    Particle q{};
    q.scale=1.7f;q.phase=.5f;q.life=3;q.age=1;q.average=1;
    q.old={1,0,0};q.p={3,2,1};
    auto sprite=appearance(q,Settings{},.5);
    assert(sprite.width==1.6875f && sprite.center.x==2.);
    assert(std::abs(sprite.alpha-.9*.42*.9)<1.e-6 && std::abs(sprite.color.x-.56)<1.e-6);
    q.life=0;q.average=20;
    sprite=appearance(q,Settings{},1);
    assert(sprite.alpha==0 && sprite.tile==12 && std::abs(sprite.color.x-.364)<1.e-6);
    Scene scene;
    {
        Domain test;
        test.settings.smokeCampfire=1;
        Source lit[]{{Kind::Campfire,{0,0,0}}};
        for(unsigned i=1;i<=10;++i) {
            assert(test.tick(.05,{},false,lit,scene,3)==i);
            assert(test.embers().empty());
        }
        test.clear();
        test.settings.smokeMode="VOLUMETRIC";
        size_t count=0;
        for(int i=0;i<35;++i) {
            test.tick(.05,{},false,lit,scene,3);
            count+=test.embers().size();
        }
        assert(count>0);
        test.clear();
        scene.outside=true;
        test.tick(.05,{},false,lit,scene,3);
        assert(test.embers().empty());
        scene.outside=false;
        test.clear();
        test.settings.smokeMode="PIXELATED";
        test.settings.smokeFire=3;
        Source fire[]{{Kind::Fire,{0,0,0}}};
        for(int i=0;i<20;++i) {
            test.tick(.05,{},false,fire,scene,3);
            assert(!test.embers().empty());
        }
        test.tick(.05,{},false,fire,scene,0);
        assert(test.embers().empty());
    }
    Domain d;
    Source one[]{{Kind::Other,{0,1,0}}};
    assert(d.tick(.05,{},true,one,scene)==0);
    assert(d.tick(.05,{},false,one,scene)==1);
    auto const first=d.particles()[0];
    assert(first.life>32 && first.life<42 && first.age==.025f);
    assert(first.radius>=.1125f && first.radius<=.1875f && first.scale>=.93f && first.scale<=2.47f);
    auto row=d.forRender(first);
    assert((row.p-(first.old+(first.p-first.old)*.1)).sq()<1.e-20);
    {
        Domain motion;
        assert(motion.tick(.05,{},false,one,scene)==1);
        auto previous=motion.forRender(motion.particles()[0]);
        int doubleTicks=0;
        for(int tick=1;tick<=30;++tick) {
            float const age=motion.particles()[0].age;
            assert(motion.tick(.05,{},false,{},scene)==1);
            auto const& live=motion.particles()[0];
            if(live.age-age>.04f) ++doubleTicks;
            auto next=motion.forRender(live);
            assert((next.old-previous.p).sq()<1.e-20);
            assert((next.p-next.old).sq()>1.e-14);
            auto const mid=appearance(next,motion.settings,.5).center;
            assert((mid-(next.p+next.old)*.5).sq()<1.e-20);
            previous=next;
        }
        assert(doubleTicks==3);
    }
    scene.outside=true;
    assert(d.tick(.05,{},false,{},scene)==1 && d.particles()[0].life<=1.3751f);
    for(int i=0;i<56;++i) d.tick(.05,{},false,{},scene);
    assert(d.particles().empty());
    scene.allowed=false;assert(!d.tick(.05,{},false,one,scene));
    scene.allowed=true;scene.outside=false;
    d.settings.smokePhysicsRange=1;assert(d.tick(.05,{},false,one,scene)==0);
    d.settings.smokePhysicsRange=100;
    d.settings.smokeOther=3;assert(d.tick(.05,{},false,one,scene)==3);
    assert(d.particles()[0].density==5);
    assert(d.tick(.05,{101,0,0},false,{},scene)==0);
    Source blaze[]{{Kind::Blaze,{}}};
    assert(!d.tick(.05,{},false,blaze,scene));
    d.settings.smokeBlaze=1;assert(d.tick(.05,{},false,blaze,scene)==1);
    d.clear();d.settings.smokeParticleLimit=4;d.settings.smokeFire=3;
    Source fireSource[]{{Kind::Fire,{0,0,0}}};
    for(int i=0;i<20;++i) d.tick(.05,{},false,fireSource,scene);
    assert(d.particles().size()==4);
    d.clear();d.settings.smokeFire=0;
    assert(d.tick(.05,{},false,fireSource,scene)==0);
    Source campSource[]{{Kind::Campfire,{0,0,0}}};
    d.settings.smokeCampfire=1;
    for(int i=0;i<100;++i) d.tick(.05,{},false,campSource,scene);
    assert(!d.particles().empty());
    for(auto const& particle:d.particles()) assert(particle.velocity.valid() && valid(particle.p));
    Domain windy,still;
    scene.breeze={1,1,1};
    assert(windy.tick(.05,{},false,one,scene)==1);
    scene.breeze={};
    assert(still.tick(.05,{},false,one,scene)==1);
    auto const dv=windy.particles().front().velocity-still.particles().front().velocity;
    assert((dv-Vec{.35,.07,.35}).sq()<1.e-12);
    Domain full;
    std::vector<Source> many;
    for(int i=0;i<4100;++i) many.push_back({Kind::Other,{double(i%64),1,double(i/64)}});
    assert(full.tick(.05,{},false,many,scene)==4096);
    assert(!full.tick(.05,{},true,{},scene));
    std::cout<<"Smoke defaults, sources, density, timing, cap, appearance, wind and collision passed\n";
}
