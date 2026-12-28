#include "Performance.h"
#include "LiveSettings.h"
#include "WeatherScene.h"
#include <cassert>
#include <iostream>
#include <map>
#if __has_include(<nlohmann/json.hpp>)
#include "PhysicsMenuStore.h"
#include <chrono>
#endif

namespace {
using namespace physics_pro;

void debrisBudget(){
    debris::World world;
    debris::Break event{{0,1,0},"minecraft:stone"};
    event.rule.mode=debris::Mode::Blocky;
    performance::Limits limits;
    for(int i=0;i<80;++i) {
        event.block.x=i;
        assert(world.spawn({&event,1},{}).spawned==1);
    }
    auto held=world.bodies()[2].id,last=world.bodies().back().id;
    world.config.maxObjects=10;
    world.config.playback=0;
    assert(world.applyLimits(limits,{},held)==70);
    assert(world.bodies().front().id==held && world.bodies().back().id==last);
    assert(world.bodies().size()==10 && world.bodies()[1].id==last-8);
    world.config.range=3;
    assert(!world.applyLimits(limits,{},held));
    limits.cleanupOutsideRange=true;
    assert(world.applyLimits(limits,{79,1,0},held)==5);
    assert(world.bodies().size()==5 && world.bodies().front().id==held);
    assert(world.applyLimits(limits,{79,1,0},0)==1);
    world.config.range=320;
    assert(!world.applyLimits(limits,{10000,0,0},0));
    world.config.maxObjects=0;
    assert(world.applyLimits(limits,{},last)==4 && world.bodies().empty());
    assert(!world.spawn({&event,1},{}).spawned);

    world.config.maxObjects=30000;
    event.block.x=0;
    for(int i=0;i<10001;++i)
        assert(world.spawn({&event,1},{}).spawned==unsigned(i<10000));
    assert(world.bodies().size()==10000);
    world.config.maxObjects=40;
    limits.collisionChecksPerBody=1;
    assert(world.applyLimits(limits,{},0)==9960);
    debris::Air air;
    auto advance=[&](double rate){
        world.config.playback=rate;
        return world.advance(.05,0,air,[](debris::Impact){});
    };
    assert(advance(0).steps==0);
    assert(advance(.5).pairLimit==1);
    limits.collisionChecksPerBody=0;
    world.applyLimits(limits,{},0);
    auto result=advance(3);
    assert(result.steps==6 && !result.pairs && !result.pairLimit);
    world.clear();
    assert(world.bodies().empty() && world.partial()==0);
}

void weatherAndFlags(){
    performance::Limits limits;
    static_assert(weatherCapacity==performance::weatherMaximum);
    assert(limits.weatherBirths(weatherCapacity,0)==weatherCapacity);
    limits.weatherParticles=40;
    limits.weatherSpawnsPerTick=3;
    assert(limits.weatherBirths(1000,0)==3 && limits.weatherBirths(1000,39)==1);
    assert(!limits.weatherBirths(1000,40) && !limits.weatherBirths(5,10));
    WeatherScene scene;
    scene.begin(1);
    auto launch=[&]{return scene.launch(Precipitation::Rain,{1,1,1},{},SurfaceConfig{},[]{return .5f;});};
    scene.extended(true,40);
    for(int i=0;i<40;++i) assert(launch());
    assert(!launch());
    scene.extended(true,7);
    assert(scene.liveCount()==7 && !launch());
    scene.begin(2);
    assert(scene.liveCount()==0);
    scene.extended(false,1);
    assert(launch() && launch());
    std::map<int,double> flags{{0,12.},{1,1.},{2,5.},{3,9.}};
    auto distance=[](double value){return value;};
    performance::limitFlags(flags,2,distance);
    assert(flags.size()==2 && flags.contains(1) && flags.contains(2));
    performance::limitFlags(flags,0,distance);
    assert(flags.empty());
}

void menuChanges(){
    menu::Changes edits;
    for(size_t i=0;i<std::size(menu::options);++i){
        auto const& option=menu::options[i];
        if(std::string_view(option.file)!="performance.json") continue;
        assert(std::string_view(option.tab)=="Performance" && menu::live(i));
        assert(!edits.set(i,option.control.high+1));
        assert(edits.set(i,option.control.kind==menu::Kind::Toggle?1:option.control.low));
    }
    ClientEffects settings{};
    assert(edits.dirty.count()==7);
    assert(jobs::lanes(0,4,16)==4 && jobs::lanes(0,8,16)==2);
    assert(jobs::lanes(0,4,0)==1 && jobs::lanes(1,8,16)==1);
    assert(jobs::lanes(8,4,16)==8 && jobs::lanes(99,4)==jobs::maximum);
    edits.apply(settings);
    auto const& limits=settings.performanceLimits;
    assert(limits.weatherParticles==1 && limits.weatherSpawnsPerTick==1);
    assert(!limits.activeBanners && !limits.collisionChecksPerBody && limits.cleanupOutsideRange);
}

#if __has_include(<nlohmann/json.hpp>)
void profile(){
    namespace fs=std::filesystem;
    auto const root=fs::temp_directory_path()/("fpp-performance-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    auto const path=root/performance::fileName;
    assert(performance::load(root).activeBanners==24);
    auto const explicitLimits=performance::parse({{"cpuThreads",4},{"clothThreads",3}});
    assert(explicitLimits.cpuThreads==4 && explicitLimits.clothThreads==3);
    menu::Store store;
    unsigned errors=0;
    auto report=[&](std::string_view,char const*){++errors;};
    store.open(root,report);
    assert(!errors && !store.save(report) && !fs::exists(path));
    size_t i=0;
    while(i<std::size(menu::options) && std::string_view(menu::options[i].path)!="/activeBanners") ++i;
    assert(i<std::size(menu::options) && store.fields[i].visible);
    store.fields[i].value=3;
    assert(store.save(report)==1 && performance::load(root).activeBanners==3);
    auto data=menu::Json::parse(menu::contents(path));
    assert(data.at("version")==1 && data.size()==2);
    data["unknown"]=99;
    std::ofstream(path,std::ios::binary)<<data.dump();
    store.open(root,report);
    store.fields[i].value=0;
    assert(store.save(report)==1 && performance::load(root).activeBanners==0);
    assert(menu::Json::parse(menu::contents(path)).at("unknown")==99);
    for(auto const& invalid:std::array<menu::Json,6>{
        menu::Json{{"weatherParticles",0}},menu::Json{{"weatherSpawnsPerTick",1.5}},
        menu::Json{{"collisionChecksPerBody",129}},menu::Json{{"activeBanners",-1}},
        menu::Json{{"cleanupOutsideRange","true"}},menu::Json{{"version",2}}}) {
        std::ofstream(path,std::ios::binary)<<invalid.dump();
        store.open(root,report);
        assert(!store.fields[i].visible);
        bool rejected=false;
        try{(void)performance::load(root);}catch(std::exception const&){rejected=true;}
        assert(rejected && store.save(report)==0 && menu::contents(path)==invalid.dump());
    }
    assert(errors==6 && fs::remove(path) && fs::remove(root));
    std::cout<<"Performance settings persistence checked. ";
}
#endif
}
int main(){
    debrisBudget();
    weatherAndFlags();
    menuChanges();
#if __has_include(<nlohmann/json.hpp>)
    profile();
#endif
    std::cout<<"Debris, weather, banner and live settings budgets passed.\n";
}
