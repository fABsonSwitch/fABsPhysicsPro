#include "TerrainBursts.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace physics_pro::debris;

int main() {
    RuleBook rules;
    Random rng{7801};
    World world;
    Break tile{{2,7,-4},"minecraft:stone"};
    tile.model={{.125,.25,.4},{.875,.75,.5}};
    tile.data=2;
    auto const eye=tile.block;
    for(unsigned i=0;i<6;++i) {
        auto result=mining::crack(tile,mining::Face(i),eye,rules,rng);
        assert(result);
        auto& b=*result;
        auto const axis=i<2?1:i<4?2:0;
        int const sign=i%2==1?1:-1;
        assert(b.position[axis]==tile.block[axis]+(sign>0?tile.model.max[axis]:tile.model.min[axis])+sign*.1f);
        assert(b.velocity[axis]*sign>0 && std::abs(b.velocity.sq()-4.)<.000002);
        assert(b.size.x>=.025f && b.size.x<=.055f && b.size.y==b.size.x && b.size.z==b.size.x);
        assert(b.u>=0 && b.u<.75 && b.v>=0 && b.v<.75 && b.uvSize==.25);
        assert(b.duration>=.5 && b.duration<=.7 && b.life==b.duration);
        assert(b.angular.sq()==0 && b.data==2 && b.name==tile.name);
        assert(world.admitParticle(std::move(b)));
        assert(world.bodies().back().id==i+1);
    }
    world.config.maxObjects=6;
    auto hit=mining::crack(tile,mining::Face::Up,eye,rules,rng);
    assert(hit && !world.admitParticle(*hit));
    world.config.maxObjects=7;
    hit->velocity.x=std::numeric_limits<double>::infinity();
    assert(!world.admitParticle(*hit));
    Air scene;
    world.advance(.05,0,scene,[](Impact){});
    assert(world.bodies().size()==6 && world.bodies()[0].position.valid());
    assert(!mining::crack(tile,mining::Face::Down,eye+Vec{96,0,0},rules,rng));
    rules.settings.range=320;
    assert(!mining::crack(tile,mining::Face::East,eye+Vec{321,0,0},rules,rng));
    rules.cracks=false;
    assert(!mining::crack(tile,mining::Face::East,eye,rules,rng));
    assert(mining::suppressBreak(rules,"stone",false));
    rules.stockParticles=true;
    assert(!mining::suppressBreak(rules,"stone",false));
    rules.settings.main.mode=Mode::Particles;
    assert(mining::suppressBreak(rules,"stone",false));
    assert(!mining::suppressBreak(rules,"stone",true));
    assert(mining::untinted("minecraft:grass_block") && mining::untinted("cauldron"));
    mining::Packet packet{eye,{1,2,3},{.25,.5,.75},0};
    size_t draws=0;
    auto gaussian=[&]{++draws;return 1.;};
    auto record=[&](Body const& b){
        if(packet.count==0) {
            assert((b.position-eye).sq()<=.007501);
            assert((b.velocity-Vec{.5,2.,4.5}).sq()==0);
        } else {
            assert((b.position-eye-packet.spread).sq()<=.007501);
            assert((b.velocity-Vec{.5,1.,1.5}).sq()==0);
        }
        assert(b.size.x>=.04f && b.size.x<=.07f);
        assert(b.angular.x>=0 && b.angular.x<4);
        return true;
    };
    assert(mining::server(tile,packet,eye,rules,rng,7,gaussian,record)==1 && draws==0);
    packet.count=8;
    assert(mining::server(tile,packet,eye,rules,rng,7,gaussian,record)==2 && draws==12);
    packet.count=999999;
    assert(mining::server(tile,packet,eye,rules,rng,4,gaussian,record)==4 && draws==36);
    rules.serverParticles=false;
    assert(mining::server(tile,packet,eye,rules,rng,4,gaussian,record)==0 && draws==36);
    {
        using namespace mining::probe;
        mining::TerrainBursts pending;
        World chips;
        rules.serverParticles=true;
        rules.settings.enabled=true;
        rules.settings.range=10;
        rules.settings.maxObjects=1000;
        chips.config.enabled=true;
        chips.config.maxObjects=1000;
        auto queue=[&](Group group=Outside,Vec where={2,7,-4},float count=9.f){
            return pending.push(group,"example:slate",3,where,count,.25f,.1f);
        };
        for(auto group:{Directed,Generic,Destroy,Silent}) assert(!queue(group));
        assert(!queue(Outside,{NAN,1,1}) && !queue(Outside,eye,INFINITY));
        assert(!pending.push(Outside,"minecraft:stone",1,eye,1,-1,0));
        assert(!pending.push(Outside,"minecraft:stone",1,eye,1,.1f,NAN));
        assert(queue(Outside,eye+Vec{10,0,0}) && pending.drain(chips,rules,eye)==0);
        assert(queue() && pending.drain(chips,rules,eye)==3);
        assert(!pending.drain(chips,rules,eye));
        for(auto const& b:chips.bodies()) {
            assert(b.name=="example:slate" && b.data==3 && b.transientParticle && b.velocity.valid());
        }
        assert(queue());
        rules.serverParticles=false;assert(!pending.drain(chips,rules,eye));
        rules.serverParticles=true;assert(!pending.drain(chips,rules,eye));
        assert(queue());chips.config.enabled=false;assert(!pending.drain(chips,rules,eye));
        chips.config.enabled=true;
        for(unsigned i=0;i<64;++i) assert(queue());
        assert(!queue() && pending.drain(chips,rules,eye)==64);
        chips.config.maxObjects=68;
        assert(queue() && pending.drain(chips,rules,eye)==1);
        assert(queue() && !pending.drain(chips,rules,eye));
    }
    std::puts("Mining faces, radius gates, admission, suppression policy and server conversion passed.");
}
