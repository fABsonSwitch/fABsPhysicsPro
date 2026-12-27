#include "BlockDebrisConfig.h"
#include <cassert>
#include <iostream>

namespace d=physics_pro::debris;
namespace e=d::effects;
namespace cfg=d::config;
using cfg::Json;
using d::Vec;
struct Sink {
    std::vector<e::Sample> drops;
    std::vector<std::pair<std::string,d::sound::Cue>> audio;
    void emit(e::Sample const& s){drops.push_back(s);}
    bool play(char const* name,d::sound::Cue const& s){audio.emplace_back(name,s);return true;}
};
struct Events : d::StepEvents {
    unsigned expiredCount{},steps{},driven{};
    void expired(d::Body const&) override {++expiredCount;}
    void finishStep() override {++steps;}
    void drive(std::span<d::Body>,double) override {++driven;}
};
static void parse() {
    auto defaults=cfg::defaults();
    auto book=cfg::parse(defaults);
    assert(book.effects.size()==4 && book.animations.size()==7 && book.effects.at(3).size()==2);
    auto& first=book.effects.at(3).front();
    assert(first.amount==4 && first.spread==.5 && first.kind==e::Kind::Lava && first.volume==.1f);
    assert(std::string_view(first.event)=="random.fizz");
    assert(book.effects.at(3)[1].kind==e::Kind::Poof && !book.effects.at(3)[1].event);
    assert(book.effects.at(4)[0].amount==6 && book.effects.at(4)[0].volume==.2f);
    assert(book.effects.at(5)[0].kind==e::Kind::ReversePortal && book.effects.at(5)[0].spread==.8);
    assert(book.effects.at(6)[0].kind==e::Kind::Splash && book.effects.at(6)[0].spread==.7);
    assert(std::string_view(book.effects.at(4)[0].event)=="mob.fox.sniff");
    assert(std::string_view(book.effects.at(5)[0].event)=="portal.portal");
    assert(std::string_view(book.effects.at(6)[0].event)=="mob.dolphin.splash");
    assert(std::string_view(e::soundEvent("minecraft:entity.fox.ambient"))=="mob.fox.ambient");
    auto empty=cfg::parseSpawn(Json::object());
    assert(empty.kind==e::Kind::Smoke && empty.amount==1 && empty.chance==1 && empty.spread==.2 && !empty.event);
    Json invalids={{"Amount",101},{"Spawn Chance",-1.},{"Velocity X",5.1},{"Velocity Y",-5.1},
                   {"Velocity Z","bad"},{"Sound Volume",2.01},{"Spread Radius",10.1},{"Type",true},{"Sound",1}};
    for(auto const& [key,bad]:invalids.items()) {
        try {(void)cfg::parseSpawn(Json{{key,bad}});assert(false);}
        catch(std::exception const&) {}
    }
    auto& array=defaults.at("animations").at("customizedAnimations");
    auto duplicate=array[3];
    duplicate["Particle Spawn"]=Json::array();
    array.push_back(duplicate);
    assert(!cfg::parse(defaults).effects.contains(3));
    auto unknown=cfg::parseSpawn({{"Type","custom:lava"},{"Sound","custom:block.lava.extinguish"}});
    assert(!unknown.event && unknown.kind==e::Kind::None);
    assert(!cfg::parseSpawn({{"Type","minecraft:lava"},{"Sound",nullptr}}).event);
}
static void chanceAndPitch() {
    e::Timeline timeline;
    Sink sink;
    auto row=cfg::parseSpawn({{"Type","minecraft:heart"},{"Amount",2},{"Spread Radius",2.},
        {"Spawn Chance",.5},{"Velocity X",.25},{"Velocity Y",-.5},{"Velocity Z",1.25},
        {"Sound Volume",.35},{"Sound","minecraft:entity.player.levelup"}});
    auto pos=Vec{1,2,3};
    timeline.begin({},1);
    unsigned calls{};
    timeline.spawn(pos,{&row,1},[&]{++calls;return .5;});
    assert(calls==1 && timeline.stats.passed==0);
    double units[]{.49,0.,.5,.75,.25,.25,.5,.75};
    calls=0;
    timeline.spawn(pos,{&row,1},[&]{assert(calls<std::size(units));return units[calls++];});
    assert(calls==8);
    timeline.flush(sink);
    assert(sink.drops.size()==2 && sink.audio.size()==1);
    assert((sink.drops[0].point-Vec{0,2,3.5}).sq()==0 && (sink.drops[1].point-Vec{.5,1.5,3}).sq()==0);
    for(auto const& p:sink.drops) assert((p.velocity-Vec{.25,-.5,1.25}).sq()==0 && p.kind==e::Kind::Heart);
    auto const& [name,cue]=sink.audio.front();
    assert(name=="random.levelup" && cue.pitch==.85f+.75f*.3f && cue.volume==.35f && (cue.position-pos).sq()==0);
    timeline.flush(sink);
    assert(sink.drops.size()==2 && sink.audio.size()==1);
    row.amount=0;
    auto unit=[](){return 0.;};
    timeline.spawn({12,0,0},{&row,1},unit);
    timeline.flush(sink);
    assert(timeline.stats.delayed==1 && sink.audio.size()==1);
    for(unsigned i=0;i<6;++i) {
        assert(sink.audio.size()==1);
        timeline.begin({12,0,0},1);timeline.flush(sink);
    }
    assert(sink.audio.size()==2 && sink.audio.back().second.pitch==.85f);
    timeline.spawn({0,0,0},{&row,1},unit);
    timeline.begin({},2);
    timeline.flush(sink);
    assert(sink.audio.size()==2);
    row.kind=e::Kind::None;
    timeline.spawn(pos,{&row,1},[&]{assert(false);return .1;});
    assert(timeline.stats.unsupported==1);
}
static void bounds() {
    e::Timeline line;
    Sink sink;
    e::Row row;
    row.amount=100;row.event=e::soundEvent("minecraft:block.glass.break");
    line.begin({},1);
    auto unit=[](){return .25;};
    for(int i=0;i<2500;++i) line.spawn({},{&row,1},unit);
    line.flush(sink);
    assert(sink.drops.size()==line.maxParticles && sink.audio.size()==line.maxCues);
    assert(line.stats.rows==line.maxRows && line.stats.limited);
    line.reset();
    line.spawn({},{&row,1},unit);line.flush(sink);
    assert(sink.drops.size()==line.maxParticles);
}
static void simulation() {
    auto data=cfg::defaults();
    data["client"]["blockSettings"]={{"Physics Type",1},{"Lifetime",.25},{"Lifetime Variance",0.},
        {"Scale",1.},{"Animation",3}};
    data["blocks"]["customizedBlocks"].push_back({{"identifier","minecraft:stone"},{"Physics Type",4},
        {"Lifetime",100},{"Lifetime Variance",30},{"Scale",8},{"Animation",6}});
    auto book=cfg::parse(data);
    d::World world;
    book.apply(world.config);
    d::Break breaks[]={{{0,2,0},"minecraft:stone"},{{2,2,0},"minecraft:dirt"}};
    for(auto& b:breaks) book(b);
    assert(book.duration("stone",0)==.25 && book.duration("dirt",.9)==.5);
    d::Rule rule{d::Mode::Blocky,.33,.57,1};
    assert(d::sampledLife(rule,.37,0.)==double(.33f+.37f*.57f));
    assert(world.spawn(breaks,{}).spawned==2);
    Events next;
    Sink sink;
    d::Air air;
    e::Timeline line;
    e::Listener listener(line,book,next);
    auto tick=[&]{
        line.begin({},1);
        world.advance(.25,0,air,[](d::Impact){},&listener);
        line.flush(sink);
    };
    tick();
    assert(sink.drops.size()==16 && sink.drops[0].kind==e::Kind::Splash && sink.audio.size()==1);
    tick();
    assert(sink.drops.size()==27 && sink.drops[16].kind==e::Kind::Lava && sink.drops[20].kind==e::Kind::Poof);
    assert(sink.audio.size()==2 && sink.audio.back().first=="random.fizz" && next.expiredCount==2);
    tick();
    assert(next.steps==30 && next.driven==30 && line.stats.bodies==2 && line.stats.rows==3);
    assert(world.spawn(breaks,{}).spawned==2);
    world.clear();tick();
    assert(next.expiredCount==2 && line.stats.bodies==2);
    d::Body chip;
    chip.name="stone";chip.transientParticle=true;
    listener.expired(chip);
    assert(next.expiredCount==3 && line.stats.bodies==2);
}
int main() {
    parse();chanceAndPitch();bounds();simulation();
    std::cout<<"Block expiry rows, defaults, pitch, limits, delayed sounds, rules and solver callbacks passed\n";
}
