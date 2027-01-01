#include "BlockDebris.h"
#include "DebrisFlow.h"
#include <cassert>
#include <chrono>
#include <cstdio>
using namespace physics_pro::debris;
static bool close(double a,double b) {return std::abs(a-b)<1.e-8;}
struct Scene {
    double surface=-1000;
    bool floor=true;
    Fluid fluid(Vec p) const {return {p.y<surface,{},{}};}
    template<class F> bool visit(Bounds,F callback) const {
        if(floor) callback(Bounds{{-100,-1,-100},{100,0,100}});
        return true;
    }
};
int main() {
    FlowCell source{1,8.f/9.f};
    auto slope=[](int x,int y,int) {return FlowCell{1,(x==1 && y==0?5.f:8.f)/9.f};};
    assert(close(fluidCurrent(source,slope).x,1));
    auto spill=[](int x,int y,int z) {
        if(y<0 && z==-1) return FlowCell{1,8.f/9.f};
        if(x) return FlowCell{2,3.f/9.f};
        return FlowCell{};
    };
    assert(close(fluidCurrent(source,spill).z,-1));
    source.falling=true;
    auto waterfall=[&](int x,int y,int z){auto c=slope(x,y,z);c.blocked=x<0;return c;};
    auto falling=fluidCurrent(source,waterfall);
    assert(close(falling.x,1/std::sqrt(37.)) && falling.y==0);
    source.bubble=1;assert(fluidCurrent(source,slope).y==8);
    source.bubble=-1;assert(fluidCurrent(source,slope).y==-2);
    Settings defaults;
    auto r=resolve({},defaults);
    assert(r.mode==Mode::Fractured && r.scale==1 && r.lifetime==4 && r.variance==3);
    assert(chance(4000,10000)==1 && chance(4001,10000)==.3 && chance(7001,10000)==.05);
    assert(chance(10001,10000)==0 && fractureChance(0,1)==1 && fractureChance(1,11)==.3);
    assert(particleChance(.05,1)==.1 && particleChance(1,9)==.1);
    assert(inRange({},{95.99,0,0},96) && !inRange({},{96,0,0},96) && inRange({},{900,0,0},320));
    auto cold=std::chrono::steady_clock::now();
    int checked=0;
    for(bool small:{false,true}) for(bool voxel:{false,true}) for(unsigned i=0;i<(small ? 3u : 13u);++i) {
        auto shapes=mesh::generate(small,i,voxel);
        assert(shapes.size()==(small?mesh::little[i]:mesh::lots[i]));
        double total=0;
        for(auto const& p:shapes) {
            ++checked;
            assert(p->volume>0 && p->box.valid() && p->faces.size()>=4);
            total+=p->volume;
            Vec sum{};
            for(auto const& t:p->faces) {
                sum=sum+(t.b-t.a).cross(t.c-t.a);
                for(auto v:{t.a,t.b,t.c}) for(int k=0;k<3;++k) {
                    assert(v[k]>=-1.e-8 && v[k]<=1.00000001);
                    if(voxel) assert(close(8*v[k],std::round(8*v[k])));
                }
            }
            assert(sum.sq()<1.e-16);
        }
        assert(close(total,1.));
    }
    double buildTime=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cold).count();
    std::printf("All patterns generated and inspected in %.2f ms\n",buildTime);
    World w;
    Scene scene;
    Break e{{0,1,0},"minecraft:stone"};
    auto spawn=[&](Mode mode){e.rule.mode=mode;return w.spawn({&e,1},{});};
    auto ignore=[](Impact){};
    {
        World chips;
        Break door{{9,2,3},"minecraft:wooden_door"};
        door.hinged=true;
        door.origin={9,2,3,9876,true};
        door.model.max.z=.1875;
        assert(chips.spawn({&door,1},{}).spawned==6);
        for(auto const& piece:chips.bodies()){
            assert(piece.origin==door.origin && piece.mode==Mode::Particles);
            assert(piece.position.z>=3 && piece.position.z<=3.1875);
        }
        door.rule.mode=Mode::Off;
        assert(chips.spawn({&door,1},{}).spawned==0);
    }
    assert(spawn(Mode::Particles).spawned==64);
    for(auto const& b:w.bodies()) {
        assert(close(b.velocity.sq(),9) && b.velocity.y>=0 && b.uvSize==.25 && b.u<=.75 && b.v<=.75);
        assert(b.size.x>=.07 && b.size.x<.13 && b.life>=4 && b.life<7);
        assert(b.position.x>=.125 && b.position.x<=.875);
    }
    w.clear();
    e.model.max.y=.5;
    assert(spawn(Mode::Particles).spawned==32);
    w.clear();
    auto small=spawn(Mode::Fractured);
    assert(small.spawned==7 || small.spawned==8);
    w.clear();
    e.model.max.y=.04;
    assert(spawn(Mode::Fractured).spawned==1);
    w.clear();e.model.max.y=1;
    assert(spawn(Mode::Crumbled).spawned>=29);
    assert(spawn(Mode::Off).spawned==0);
    for(auto name : {"minecraft:fire","fire","minecraft:soul_fire","soul_fire"}) {
        e.name=name;
        assert(spawn(Mode::Fractured).skipped==1);
    }
    for(auto name : {"minecraft:campfire","minecraft:soul_campfire","custom:fire","custom:soul_fire"}) {
        e.name=name;
        w.clear();
        assert(spawn(Mode::Blocky).spawned==1);
    }
    e.name="minecraft:tnt";
    assert(spawn(Mode::Blocky).skipped==1);
    e.name="minecraft:stone";
    w.clear();
    assert(spawn(Mode::Blocky).spawned==1);
    auto b=w.bodies().front();
    assert(close(b.position.y,1.5) && close(b.point({0,0,0}).y,1));
    assert(w.advance(.0125,0,scene,ignore).steps==0 && close(w.partial(),.5));
    assert(w.advance(.0125,0,scene,ignore).steps==1);
    assert(close(w.bodies()[0].velocity.y,b.velocity.y-.025*9.81));
    w.config.playback=.5;
    w.config.dimension[2].gravity={3,0,0};
    b=w.bodies()[0];
    assert(w.advance(.05,2,scene,ignore).steps==1 && close(w.bodies()[0].velocity.x,b.velocity.x+.075));
    scene.surface=100;
    b=w.bodies()[0];
    assert(w.advance(.05,0,scene,ignore).wet==1);
    assert(close(w.bodies()[0].velocity.y,(b.velocity.y+.05)*(1.-.025*2.355)));
    auto f=acceleration({},Fluid{true,{1,0,0},Vec{1,.5,-1}});
    assert(close(f.x,1.6) && close(f.y,3) && close(f.z,3));
    scene.surface=-100;w.config.playback=1;
    w.clear();e.rule.lifetime=10;e.rule.variance=0;
    assert(spawn(Mode::Blocky).spawned==1);
    for(int i=0;i<120;++i) w.advance(.05,0,scene,ignore);
    assert(w.bodies()[0].sleeping);
    scene.floor=false;
    w.advance(.05,0,scene,ignore);
    assert(!w.bodies()[0].sleeping && w.bodies()[0].velocity.y<0);
    for(int i=0;i<81;++i) w.advance(.05,0,scene,ignore);
    assert(w.bodies().empty());
    World pair;
    Air air;
    pair.config.dimension[0].gravity={};
    auto makePair=[&] {
        pair.spawn({&e,1},{});
        pair.spawn({&e,1},{});
    };
    int pairs=0;
    for(int trial=0;trial<30;++trial) {
        pair.clear();
        makePair();
        auto const sum=pair.bodies()[0].velocity+pair.bodies()[1].velocity;
        assert(close(pair.bodies()[0].mass(),.1));
        auto stats=pair.advance(.025,0,air,ignore);
        pairs+=stats.pairs;
        assert((sum-pair.bodies()[0].velocity-pair.bodies()[1].velocity).sq()<1.e-14);
    }
    assert(pairs>0);
    assert(pair.advance(5,0,air,ignore).steps==10);
    for(unsigned dim=0;dim<3;++dim) for(double rate:{.5,1.,2.}) {
        World test;
        test.config.playback=rate;
        test.config.dimension[dim].gravity={0,-9.81-double(dim),0};
        test.config.dimension[dim].buoyancy={0,2.+double(dim),0};
        assert(test.spawn({&e,1},{}).spawned==1);
        Scene tank;
        tank.floor=false;
        double vy=test.bodies()[0].velocity.y;
        auto dry=test.advance(.05,dim,tank,ignore);
        assert(dry.steps==unsigned(2*rate));
        vy-=(9.81+dim)*.025*dry.steps;
        assert(close(test.bodies()[0].velocity.y,vy));
        tank.surface=100;
        auto wet=test.advance(.05,dim,tank,ignore);
        assert(wet.wet==1 && wet.steps==dry.steps);
        for(unsigned i=0;i<wet.steps;++i) vy=(vy+(2.+dim)*.025)*(1.-.025*2.355);
        assert(close(test.bodies()[0].velocity.y,vy));
    }
    w.config.maxObjects=25;
    assert(spawn(Mode::Particles).limited==39);
    w.clear();
    w.config.maxObjects=10000;
    scene.floor=true;
    int impacts=0;
    scene.surface=-1;
    e.block.y=15;
    for(int i=0;i<10;++i) spawn(Mode::Fractured);
    scene.surface=5;
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<80;++i) w.advance(.025,0,scene,[&](Impact hit){assert(hit.speed>4.52);++impacts;});
    assert(impacts>0);
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::printf("%d closed shapes, %zu active bodies, %d water entries, %.3f ms per 25 ms synthetic step\n",
                checked,w.bodies().size(),impacts,ms/80);
    for(auto const& body:w.bodies()) {
        assert(body.position.valid() && body.velocity.valid());
        assert(close(body.rotation.v.sq()+body.rotation.w*body.rotation.w,1.));
        assert(body.position.y>=body.extent().y-1.e-8);
    }
}
