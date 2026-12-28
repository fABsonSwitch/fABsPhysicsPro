#include "Fire.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro::flames;
namespace smoke=physics_pro::smoke;

static void checkEmberSprites() {
    Domain domain;
    domain.settings.smokeEmberParticlesAmount=1;
    smoke::Settings air;
    std::vector<smoke::Vec> const origins(40,smoke::Vec{0,2,0});
    auto clear=[](smoke::Vec){return false;};
    domain.tick({},{},air,false,clear,origins);
    assert(domain.particles().size()==origins.size());
    int ticks=0;
    while(!domain.particles().empty() && ticks<61) {
        for(auto const& particle:domain.particles()) {
            assert(particle.type==Type::Ember);
            for(float scale:{.25f,1.f,4.f}) {
                domain.settings.fireParticleScale=scale;
                for(double partial:{0.,.5,1.}) {
                    auto const image=appearance(particle,domain.settings,partial);
                    assert(image.tile==65 && image.inset()==15.5);
                    assert(std::abs(image.width-.035)<1.e-7 && image.width==image.height);
                    assert(image.alpha==1.);
                }
            }
        }
        domain.tick({},{},air,false,clear);
        ++ticks;
        if(ticks<20) assert(domain.particles().size()==origins.size());
    }
    assert(domain.particles().empty() && ticks<=60);
    std::cout<<"40 smoke embers checked through expiry at three flame scales\n";
}

static void checkExtraSmoke() {
    auto clear=[](smoke::Vec){return false;};
    for(auto kind:{smoke::Kind::Fire,smoke::Kind::SoulFire})
    for(auto mode:{"OFF","PIXELATED","VOLUMETRIC"})
    for(bool nether:{false,true}) for(bool allowNether:{false,true}) for(bool extra:{false,true}) {
        smoke::Settings air;
        air.smokeMode=mode;
        air.smokeInNether=allowNether;
        bool const on=air.smokeMode!="OFF";
        assert(air.mutesNetherFire(nether)==(on && nether && !allowNether));
        assert(air.runs(nether)==(on && (!nether || allowNether)));
        Domain d;
        d.settings.fireSmokeParticles=extra;
        smoke::Source const sources[]{{kind,{0,70,0}}};
        for(int i=0;i<100;++i) d.tick({0,70,0},sources,air,nether,clear);
        assert((d.spawned[unsigned(Type::Puff)]>0)==(!on && extra));
        assert(d.spawned[unsigned(Type::Flame)]>0);
    }
    smoke::Vec const origin{-3,70,2};
    assert(smoke::insideSmokeSource({-2.5,71.25,2.5},origin));
    assert(!smoke::insideSmokeSource({-1.5,71.25,2.5},origin));
    assert(!smoke::insideSmokeSource({-2.5,71.51,2.5},origin));
    std::cout<<"48 fire/soul fire smoke settings and dimensions checked\n";
}

int main() {
    for(float size : {.25f,1.f,4.f}) {
        Settings options;
        options.fireParticleScale=size;
        Particle tall{};
        tall.type=Type::Long;
        tall.life=1;
        tall.height=3;
        tall.width=1;
        tall.old.y=1;
        tall.p.y=3;
        auto block=appearance(tall,options,.5);
        tall.actor=true;
        auto mob=appearance(tall,options,.5);
        assert(mob.center.y==block.center.y && mob.center.y==2.+.375*size);
        assert(std::abs(mob.height-1.31*block.height)<1.e-5);
        tall.type=Type::Flame;
        assert(appearance(tall,options,.5).center.y==2.);
    }
    checkExtraSmoke();
    checkEmberSprites();
    Settings cfg;
    assert(cfg.valid() && cfg.limit()==4096 && cfg.fireParticleLimit==100000 && cfg.burnsBodies());
    cfg.fireParticleLimit=0;
    assert(!cfg.valid());
    cfg.fireParticleLimit=250000;
    cfg.fireOpacityPower=.05f;
    cfg.fireEmissionPower=8;
    cfg.fireParticleAmount=4;
    cfg.mobFireParticleAmount=8;
    cfg.fireParticleScale=.25f;
    assert(cfg.valid());
    cfg.fireEmissionPower=std::numeric_limits<float>::infinity();
    assert(!cfg.valid());
    assert(opacity(Type::Flame,0,false)==0 && opacity(Type::Spark,1,false)==0);
    assert(std::abs(opacity(Type::Long,.3,false)-.9899)<1.e-6);
    assert(opacity(Type::Flame,.1,true)>opacity(Type::Flame,.1,false));
    assert(opacity(Type::Spark,.25,false)==1);
    Domain world;
    smoke::Settings air;
    auto clear=[](Vec){return false;};
    std::vector<Source> attached;
    auto checkFaces=[&](Kind k,bool floor) {
        attached.clear();
        faces({k,{0,0,0}},floor,[](Vec p){return p.y>0 || p.x<0 || p.z>0;},
              [&](Source s){attached.push_back(s);});
    };
    checkFaces(Kind::SoulFire,false);
    assert(attached.size()==1 && attached.front().fireNormal==1);
    checkFaces(Kind::Fire,true);
    assert(attached.size()==1 && attached.front().fireNormal==1);
    checkFaces(Kind::Fire,false);
    assert(attached.size()==3);
    assert(std::abs(spawnPoint(attached[0],.5,.5,.025).y-.695)<1e-6);
    assert(std::abs(spawnPoint(attached[1],.5,.5,.025).z-.775)<1e-6);
    assert(std::abs(spawnPoint(attached[2],.5,.5,.025).x-.225)<1e-6);
    world.tick({},attached,air,false,clear);
    assert(world.spawned[0]==33 && world.covers({Kind::Fire,{0,0,0}}));
    world.clear();
    Source fire[]={{Kind::Fire,{0,0,0}}};
    world.tick({},fire,air,false,clear);
    assert(world.spawned[0]==11 && world.spawned[1]==11 && world.spawned[2]==2 && world.spawned[3]==1);
    assert(world.particles().size()==25);
    world.tick({},fire,air,false,clear);
    assert(world.spawned[0]==12 && world.spawned[1]==12);
    auto p=world.particles().front();
    assert(p.p.y>p.old.y && p.speed>=.54 && p.speed<=.9 && p.life>=1.5 && p.life<=2);
    auto sprite=appearance(p,world.settings,.5);
    assert(sprite.alpha>0 && sprite.tile<64 && sprite.inset()==.5 && sprite.color.x>sprite.color.z);
    assert(std::abs(sprite.center.y-(p.old.y+p.p.y)*.5)<1.e-7);
    auto tuned=world.settings;
    tuned.fireOpacityPower=3;
    tuned.fireEmissionPower=0;
    tuned.fireParticleScale=2;
    auto dark=appearance(p,tuned,.5);
    assert(dark.width==2*sprite.width && dark.alpha<sprite.alpha && dark.color.sq()==0);
    auto blocked=p;
    advance(blocked,.04225,.2,true);
    advance(p,.04225,.2,false);
    assert(blocked.v.y<p.v.y);
    for(int i=0;i<60;++i) world.tick({}, {},air,false,clear);
    assert(world.particles().empty());
    world.clear();
    Source soul[]={{Kind::SoulFire,{1,1,1}}};
    world.tick({},soul,air,true,clear);
    auto cold=appearance(world.particles().front(),world.settings,1);
    assert(cold.color.z>cold.color.x);
    world.tick({300,0,0},soul,air,true,clear);
    assert(world.particles().empty());
    world.clear();
    world.settings.fireVfx=false;
    world.tick({},fire,air,false,clear);
    assert(!world.settings.burnsBodies() && world.particles().empty());
    Source actor[]={{Kind::BurningActor,{1,2,3},{.12,0,0},123,{.4,.9,.4}}};
    for(int i=0;i<10;++i) {
        actor[0].p=actor[0].p+actor[0].velocity;
        world.tick({},actor,air,false,clear);
    }
    assert(world.spawned[0]==8 && world.spawned[1]==6);
    assert(world.particles().front().actor && world.particles().front().life<=1.32f);
    world.clear();
    world.settings.mobFireVfx=false;
    world.settings.fireVfx=true;
    actor[0].kind=Kind::BurningBody;
    actor[0].soul=true;
    for(int i=0;i<6;++i) world.tick({},actor,air,false,clear);
    assert(!world.particles().empty() && world.particles().front().soul);
    auto fragment=world.particles().front();
    fragment.type=Type::Flame;
    fragment.priorAge=fragment.age=fragment.life*.2f;
    auto cyan=appearance(fragment,world.settings,1);
    fragment.soul=false;
    auto hot=appearance(fragment,world.settings,1);
    assert(cyan.color.z>cyan.color.x && hot.color.x>hot.color.z && hot.color.y>.9);
    assert(hot.alpha==cyan.alpha && hot.alpha>0);
    fragment.owner.kind=Kind::BurningActor;
    assert(appearance(fragment,world.settings,1).alpha==hot.alpha);
    fragment.priorAge=fragment.age=fragment.life*.95f;
    assert(appearance(fragment,world.settings,1).color.z<hot.color.z);
    world.clear();
    world.settings.firePhysicsRigidBodiesV2=false;
    for(int i=0;i<6;++i) world.tick({},actor,air,false,clear);
    assert(world.particles().empty());
    air.smokeMode="VOLUMETRIC";
    air.smokeVolumeFire=1;
    world.settings.fireVfx=false;
    world.settings.smokeEmberParticlesAmount=3;
    world.tick({},fire,air,true,clear);
    assert(world.particles().empty());
    Vec const events[]{{.5,.4,.5},{.6,.7,.6}};
    world.tick({},fire,air,false,clear,events);
    assert(world.spawned[4]==2);
    auto ember=world.particles().front();
    world.tick({}, {},air,false,clear);
    auto const& next=world.particles().front();
    assert(next.p.y>ember.p.y && next.v.y<ember.v.y && next.v.valid());
    world.tick({}, {},air,false,[](Vec){return true;});
    assert(world.particles().empty());
    world.clear();
    air.smokeMode="OFF";
    world.settings={};
    world.settings.fireSmokeParticles=true;
    world.settings.fireParticleAmount=0;
    for(int i=0;i<100;++i) world.tick({},fire,air,false,clear);
    assert(world.spawned[5]>0 && !world.spawned[0]);
    world.clear();
    world.settings={};
    world.settings.fireParticleAmount=4;
    std::vector<Source> many;
    for(int i=0;i<256;++i) many.push_back({Kind::Fire,{double(i%16),0,double(i/16)}});
    world.tick({},many,air,false,clear);
    assert(world.particles().size()==4096);
    world.clear();
    world.settings.fireParticleLimit=3;
    world.tick({},many,air,false,clear);
    assert(world.particles().size()==3);
    world.tick({std::numeric_limits<double>::quiet_NaN(),0,0},many,air,false,clear);
    assert(world.particles().empty());
    std::cout<<"Fire rates, motion, alpha, actor and body gates, embers, smoke and limits checked\n";
}
