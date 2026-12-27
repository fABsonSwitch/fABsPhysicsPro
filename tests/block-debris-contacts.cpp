#include "BlockDebrisContacts.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::debris;
struct Backend {
    std::vector<sound::Cue> played;
    std::optional<std::string> hit(Body const& b) {
        if(b.name=="unknown") return {};
        if(b.name.starts_with("minecraft:")) return "hit.stone";
        return b.name;
    }
    bool play(std::string const& event,sound::Cue const& cue) {
        assert(event=="hit.stone");
        played.push_back(cue);
        return true;
    }
};
struct Floor : Air {
    template<class F> bool visit(Bounds,F&& f) const {
        f(Bounds{{-30000000,-1,-10},{30000000,0,10}});
        return true;
    }
};
Body sample(Vec p,Vec v) {
    Body b;
    b.name="hit.stone";b.size={1,1,1};b.life=10;b.uvSize=.25;
    b.position=p;b.velocity=v;b.mode=Mode::Particles;
    return b;
}
static void timing() {
    sound::Feedback<Backend> audio;
    auto& log=audio.backend.played;
    uint64_t now=1000000000;
    auto tick=[&](int n=1) {
        while(n-->0) audio.beginAt({999,0,0},1,2.f,now+=50000000);
    };
    auto emit=[&](uint64_t id,double x) {
        Body body=sample({x,0,0},{});
        body.id=id;
        audio.contact(body,nullptr,body.position,{0,.1,0},1.);
        audio.finishStep();
    };
    audio.beginAt({},1,1.f,now);
    emit(1,10);
    emit(2,16);
    emit(3,10.125);
    emit(4,12);
    assert(log.size()==1 && log[0].key==1 && audio.queued()==3);
    for(int i=0;i<40;++i) audio.finishStep();
    // Queued sounds outlive the source. Moving the camera or changing the
    // volume slider later does not recompute delay or impact gain.
    tick(4);
    assert(log.size()==1);
    tick();
    assert(log.size()==2 && log[1].key==3 && log[1].volume==.25f && log[1].position.x==10.125);
    tick();
    assert(log.size()==3 && log[2].key==4);
    tick(2);
    assert(log.size()==4 && log[3].key==2 && !audio.queued());
    assert(audio.stats.played==4 && audio.stats.delayed==3);
    assert(audio.stats.delivered==3 && audio.stats.delayedTicks==5+6+8);
    assert(audio.stats.peakGain==.25f);
    emit(5,0);
    audio.beginAt({},2,1.f,now);
    assert(!audio.queued() && audio.stats.discarded==1);
    emit(6,12);
    audio.beginAt({},2,0.f,now);
    assert(!audio.queued() && audio.stats.discarded==2);
    audio.beginAt({},2,1.f,now);
    emit(7,14);
    audio.beginAt({},0,1.f,now);
    emit(8,1);
    assert(log.size()==4 && audio.stats.discarded==3);
    audio.beginAt({},1,1.f,now);
    for(unsigned n=0;n<257;++n) emit(n+1,100);
    assert(audio.queued()==256 && audio.stats.limited==1);
    audio.reset();tick(50);
    assert(!audio.queued() && log.size()==4 && audio.stats.discarded==259);
    // Float32 squared impulse crosses the threshold while float64 does not.
    Vec const edge{.0005477225575051661,.004438468204234429,0};
    Body body=sample({999,0,0},{});
    body.id=300;
    assert(edge.sq()<=.00002 && sound::impulseSquared(edge)>.00002);
    audio.contact(body,nullptr,body.position,edge,1.);
    assert(log.size()==5 && log.back().volume>0 && log.back().volume<.000001f);
}
int main() {
    timing();
    sound::Feedback<Backend> audio;
    auto& log=audio.backend.played;
    uint64_t now=1000000000ULL;
    Floor floor;
    World world,control;
    auto b=sample({21000000.125,.51,0},{0,-4,0});
    assert(world.admitParticle(b) && control.admitParticle(b));
    for(int i=0;i<80;++i) {
        audio.begin(1,now);
        world.advance(.025,0,floor,[](Impact){},&audio);
        control.advance(.025,0,floor,[](Impact){});
        auto const& a=world.bodies().front();
        auto const& c=control.bodies().front();
        assert((a.position-c.position).sq()==0 && (a.velocity-c.velocity).sq()==0);
        now+=25000000;
    }
    assert(log.size()==1 && audio.stats.crossings==1 && world.bodies().front().sleeping);
    assert(log.front().position.x==21000000.125 && std::abs(log.front().position.y)<1.e-7);
    assert(log.front().volume==.25f && log.front().pitch>=.85f && log.front().pitch<=1.15f);
    world.clear();
    assert(world.admitParticle(sample({-.49,2,0},{1,0,0})));
    assert(world.admitParticle(sample({.49,2,0},{-1,0,0})));
    audio.begin(2,now);
    auto stats=world.advance(.025,0,floor,[](Impact){},&audio);
    assert(stats.pairs==1 && log.size()==2 && log.back().volume==.5f);
    assert(world.bodies()[0].lastSoundNs==now && world.bodies()[1].lastSoundNs==now);
    b.id=22;
    auto contact=[&](Body& x,Body* partner=nullptr,double force=.3) {
        audio.contact(x,partner,x.position,{0,.15,0},force);
    };
    audio.reset();audio.begin(1,now);
    contact(b,nullptr,.25);
    audio.finishStep();
    assert(log.size()==2);
    contact(b);
    auto c=b;c.id=33;c.lastSoundNs=0;
    contact(c);
    assert(log.size()==3 && c.lastSoundNs==0);
    audio.finishStep();audio.finishStep();
    audio.begin(1,now+sound::cooldownNs);
    contact(b);audio.finishStep();audio.finishStep();
    assert(log.size()==3);
    audio.begin(1,now+sound::cooldownNs+1);
    contact(b);audio.finishStep();
    assert(log.size()==4);
    b.name="unknown";
    audio.begin(1,now*3);
    contact(b,&c);audio.finishStep();
    assert(log.size()==5 && log.back().key==c.id);
    audio.begin(0,now*4);
    contact(c);audio.finishStep();
    assert(log.size()==5);
    for(auto id:{"minecraft:anvil","minecraft:damaged_anvil","minecraft:chipped_anvil","minecraft:bell"}) {
        audio.reset();audio.begin(1,now*5);
        b.name=id;b.lastSoundNs=0;
        contact(b);audio.finishStep();
        assert(log.back().key==b.id && log.back().volume==.1625f);
    }
    assert(log.size()==9);
    auto lookups=audio.stats.lookups;
    for(auto id:{"minecraft:cactus_flower","minecraft:dried_ghast","minecraft:red_shrub",
                 "minecraft:resin_clump","minecraft:resin_block","minecraft:shelf_mushroom"}) {
        audio.reset();audio.begin(2,now*6);
        b.name=id;b.lastSoundNs=c.lastSoundNs=0;
        contact(b,&c);
        assert(b.lastSoundNs==now*6 && c.lastSoundNs==now*6);
        assert(log.size()==9 && audio.stats.lookups==lookups);
        audio.finishStep();
    }
    assert(audio.stats.silent==6);
    static_assert(sound::blockMaterial(1,"custom:anvil").volume==1.f);
    static_assert(sound::blockMaterial(7,"custom:resin_block").hit);
    static_assert(sound::blockMaterial(9,"anvil").volume==.3f);
    std::puts("Terrain landing, resting threshold, pair impulses, cooldown, fallback, gain, silence and simulation invariance passed");
}
