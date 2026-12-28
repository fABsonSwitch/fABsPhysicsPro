// Runs the production host file against a small stand-in SDK. Checks who and
// what a server can affect with and without an opt-in.
// From a VS x64 developer shell in the repository root:
// python tests/test_server_isolation.py .
// python tests/make-host-sdk.py src build/host-sdk
// cl /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /DNOMINMAX /Ibuild/host-sdk /Itests/collapse-host-sdk /Iinclude /Isrc /I"%NLOHMANN_INCLUDE%" tests/collapse-host.cpp /Fo:build/ /Fe:build/collapse-host.exe
// build/collapse-host.exe
#undef NDEBUG
#include "host_sdk.h"
#include <cassert>
#include <iostream>
#include "BlockCollapseHost.cpp"
using namespace physics_pro::debris::collapse;
using J=nlohmann::json;
namespace fs=std::filesystem;
namespace {
auto& bus=ll::event::EventBus::getInstance();
fs::path file;
void write(std::string const& text) {std::ofstream(file,std::ios::trunc)<<text;}
struct World {
    Level level;
    Dimension overworld;
    Player player;
    World() {
        player.level=&level;player.dimension=&overworld;level.players={&player};
        // One pillar under a plank floor that runs past the opted-in region.
        put(0,0,0);
        for(int x=-12;x<=12;++x) for(int z=-12;z<=12;++z) put(x,1,z);
    }
    void put(int x,int y,int z,char const* name="minecraft:oak_planks") {overworld.source.blocks[{x,y,z}].name=name;}
    size_t count() const {return overworld.source.blocks.size();}
    void hit(int x=0,int y=0,int z=0) {
        BlockPos p{x,y,z};
        if(hooks) {Broken mode(player);mode.detour(p,1);} else {GameMode mode(player);mode.$destroyBlock(p,1);}
    }
    void run(int ticks=200) {for(int i=0;i<ticks;++i) bus.publish(ll::event::ServerLevelTickEvent{level});}
    // Blocks lost beyond the one the player broke.
    size_t lost() {auto before=count();hit();run();return before-count()-1;}
};
J const optIn={{"enabled",true},{"levelId","world-a"},{"min",{-3,-5,-3}},{"max",{3,10,3}},{"collapseSpeed",1}};
void with(J const& data) {assert(disable());write(data.dump());assert(enable());}
template<class F> size_t lostWith(F change) {World w;change(w);return w.lost();}
}
int main() {
    auto const folder=fs::temp_directory_path()/"fpp-collapse-host-test";
    if(!fs::create_directory(folder)) {
        std::cerr<<"Test folder already in use: "<<folder<<'\n';
        return 1;
    }
    ll::mod::NativeMod::current()->dir=folder;
    file=folder/"collapse.json";

    // No opt-in: the server installs nothing and a break stays vanilla.
    auto inert=[&](char const* why) {
        assert(enable());
        if(hooks || !bus.list.empty() || World{}.lost()) {std::cerr<<why<<"\n";assert(false);}
        assert(disable());
    };
    inert("missing file");
    for(auto text:{"","{","[]","null","{}","{\"enabled\":false}","{\"enabled\":1}","{\"enabled\":\"true\"}","{\"enabled\":true}"})
        {write(text);inert(text);}
    for(auto key:{"enabled","levelId","min","max"}) {auto d=optIn;d.erase(key);write(d.dump());inert(key);}
    {auto d=optIn;d["enabled"]=false;write(d.dump());inert("disabled profile");}
    {auto d=optIn;d["operatorsOnly"]="no";write(d.dump());inert("bad operator flag");}

    // Opted in: a break inside the region removes only blocks inside it.
    with(optIn);
    assert(hooks==1 && bus.list.size()==2);
    {
        World w;
        // Every plank inside falls. Reaching the edge must not stop the rest.
        assert(w.lost()==49);
    }
    {
        // An uneven region meets one edge first and still finishes the others.
        auto d=optIn;d["min"][0]=-1;with(d);
        assert(World{}.lost()==35);
        with(optIn);
        World w;w.lost();
        for(int x=-12;x<=12;++x) for(int z=-12;z<=12;++z) if(std::abs(x)>3 || std::abs(z)>3)
            assert(!w.overworld.source.getBlock({x,1,z}).isAir());
    }
    {
        World w;
        for(int x=-4;x<=4;++x) for(int z=-4;z<=4;++z)
            if(std::abs(x)==4 || std::abs(z)==4) w.put(x,1,z,"minecraft:web");
        assert(w.lost()==49);
        assert(w.overworld.source.getBlock({4,1,0}).name=="minecraft:web");
        auto floor=optIn;floor["min"][1]=1;with(floor);
        World other;other.put(1,0,0,"minecraft:web");
        other.hit(0,1,0);other.run();
        assert(other.overworld.source.getBlock({1,1,0}).isAir());
        assert(other.overworld.source.getBlock({1,0,0}).name=="minecraft:web");
    }
    // A stopped chain cannot remove more blocks, pay stale drops or restart.
    for(int cause=0;cause<5;++cause) for(int stage=0;stage<3;++stage) {
        with(optIn);
        World w;Dimension other;
        Block::drops=0;
        auto interrupt=[&]{
            if(cause==0) w.level.players.clear();
            if(cause==1) w.player.dimension=&other;
            if(cause==2) w.player.op=false;
            if(cause==3) bus.publish(ll::event::ServerStoppingEvent{});
            if(cause==4) assert(disable());
        };
        if(stage==0) onDestroy=interrupt;
        w.hit();
        if(stage==1) onDestroy=interrupt;
        if(stage==2) onDrop=interrupt;
        w.run(2);
        onDestroy={};onDrop={};
        assert(queue.empty() && w.level.destroyed==(stage==0?0u:1u));
        assert(Block::drops==(stage==2?1u:0u));
    }
    with(optIn);
    {World w;w.hit();refuseUnhook=true;
     assert(!disable() && queue.empty() && !enable() && bus.list.size()==2 && hooks==1);
     refuseUnhook=false;write("{}");
     assert(enable() && !hooks && bus.list.empty());}
    with(optIn);
    // Who may start it.
    assert(!lostWith([](World& w){w.player.op=false;}));
    assert(!lostWith([](World& w){w.player.adventure=true;}));
    assert(!lostWith([](World& w){w.player.spectator=true;}));
    assert(!lostWith([](World& w){w.player.alive=false;}));
    // Another world, dimension or a client prediction of the same break.
    assert(!lostWith([](World& w){w.level.id="world-b";}));
    assert(!lostWith([](World& w){w.level.id="";}));
    assert(!lostWith([](World& w){w.player.dim=1;}));
    assert(!lostWith([](World& w){w.level.client=true;}));
    // A predicted break stays inert even if that level later ticks as a host.
    {World w;w.level.client=true;w.hit();w.level.client=false;auto n=w.count();w.run();assert(w.count()==n);}
    // Blocks this player may not break, and containers, stay.
    assert(!lostWith([](World& w){w.overworld.source.permit=[](BlockPos const& p){return p==BlockPos{0,0,0};};}));
    assert(!lostWith([](World& w){for(auto& [p,b]:w.overworld.source.blocks) if(p.y==1) b.type.container=true;}));
    assert(!lostWith([](World& w){for(auto& [p,b]:w.overworld.source.blocks) if(p.y==1) b.name="minecraft:gold_block";}));
    // A break just outside the region never starts one.
    {World w;w.put(4,0,0);auto n=w.count();w.hit(4,0,0);w.run();assert(w.count()==n-1);}
    // Cobweb is readable outside the region, but breaking it there starts nothing.
    {World w;w.put(4,0,0,"minecraft:web");auto n=w.count();w.hit(4,0,0);w.run();assert(w.count()==n-1);}
    // Losing the right to build, leaving or switching level stops a chain.
    for(int how=0;how<4;++how) {
        World w;w.hit();
        World other;
        if(how==0) w.player.op=false;
        if(how==1) w.level.players.clear();
        if(how==2) w.player.dimension=&other.overworld;
        if(how==3) {other.run();w.level.id="world-b";}
        auto n=w.count(),m=other.count();
        w.run();assert(w.count()==n && other.count()==m);
    }
    // A stopped server or unloaded mod drops queued chains.
    {World w;w.hit();bus.publish(ll::event::ServerStoppingEvent{});auto n=w.count();w.run();assert(w.count()==n);}
    {World w;w.hit();assert(disable());assert(!hooks && bus.list.empty());auto n=w.count();w.run();assert(w.count()==n);}
    // Deleting the profile and enabling again returns to vanilla.
    fs::remove(file);inert("removed profile");

    // Letting non-operators start it is a second, separate choice.
    {auto d=optIn;d["operatorsOnly"]=false;with(d);assert(lostWith([](World& w){w.player.op=false;})>0);}
    // Drops follow the profile and never exceed the removed blocks.
    {auto d=optIn;d["dropBlocks"]=false;with(d);Block::drops=0;assert(World{}.lost()>0 && !Block::drops);}
    {with(optIn);Block::drops=0;auto n=World{}.lost();assert(Block::drops==n);}
    assert(disable());
    assert(fs::remove(file));
    assert(fs::remove(folder));
    std::cout<<"Server collapse opt-in, region, player, permission and shutdown checks passed\n";
}
