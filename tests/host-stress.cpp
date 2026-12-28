// Bounded multi-player stress for the production BlockCollapseHost.cpp.
// Use the same SDK and compiler flags as collapse-host.cpp.
#undef NDEBUG
#include "host_sdk.h"
#include <cassert>
#include <algorithm>
#include <iostream>
#include <random>
#include <cstdlib>
#include <new>

static unsigned long long allocations=0;
void* operator new(size_t bytes) {
    ++allocations;
    if(auto* p=std::malloc(bytes?bytes:1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,size_t) noexcept {std::free(p);}
#include "BlockCollapseHost.cpp"
using namespace physics_pro::debris::collapse;
using J=nlohmann::json;
namespace fs=std::filesystem;
namespace {
auto& bus=ll::event::EventBus::getInstance();
fs::path file;
void write(J const& d) {std::ofstream(file,std::ios::trunc)<<d.dump();}
J profile(int speed=1,int most=100) {
    return {{"enabled",true},{"levelId","world-a"},{"min",{-3,-5,-3}},{"max",{4000,300,4000}},
            {"collapseSpeed",speed},{"maxCollapseObjects",most}};
}
void with(J const& d) {assert(disable());write(d);assert(enable());}
void put(Dimension& d,int x,int y,int z,char const* name="minecraft:oak_planks") {d.source.blocks[{x,y,z}].name=name;}
void hit(Player& p,int x,int y,int z) {
    BlockPos at{x,y,z};
    if(hooks) {Broken mode(p);mode.detour(at,1);} else {GameMode mode(p);mode.$destroyBlock(at,1);}
}
void tickLevel(Level& level) {bus.publish(ll::event::ServerLevelTickEvent{level});}
void join(Player& p,Level& level,Dimension& d,uint64_t id) {
    p.level=&level;p.dimension=&d;p.id={id};level.players.push_back(&p);
}

// Every player owns one pad, so each lost block can be traced to its chain.
constexpr int people=8,gap=32,half=5;
void pad(Dimension& d,int i) {
    int const c=i*gap+8;
    put(d,c,0,8);
    for(int x=-half;x<=half;++x) for(int z=-half;z<=half;++z) put(d,c+x,1,8+z,(x+z)%7?"minecraft:oak_planks":"minecraft:dirt");
}
size_t padCount(Dimension const& d,int i) {
    size_t n=0;int const c=i*gap+8;
    for(int x=-half;x<=half;++x) for(int z=-half;z<=half;++z) for(int y=0;y<=1;++y) n+=d.source.blocks.contains({c+x,y,8+z});
    return n;
}
struct Totals {uint64_t ticks{},starts{},removed{},revoked{},left{},moved{},switched{},toggles{},stops{};};
void run(unsigned seed,Totals& t) {
    std::mt19937 rng(seed);
    auto roll=[&](int n){return int(rng()%unsigned(n));};
    constexpr int speeds[]={0,1,2,10},most[]={1,20,100,10000};
    auto const speed=speeds[seed%4];auto const cap=most[(seed/4)%4];
    with(profile(speed,cap));
    Level level,other;other.id="world-b";
    Dimension over,nether;
    std::array<Player,people> players;
    std::array<bool,people> online{},idle{};
    std::array<size_t,people> last{};
    uint64_t nextId=1;
    for(int i=0;i<people;++i) {join(players[i],level,over,nextId++);online[i]=true;idle[i]=true;pad(over,i);pad(nether,i);}
    // Guard blocks above the region and in the other dimension never change.
    for(int i=0;i<people;++i) put(over,i*gap+8,301,8);
    auto const netherBlocks=nether.source.blocks.size();
    Block::drops=0;uint64_t removed=0;
    auto allIdle=[&]{idle.fill(true);};
    for(int step=0;step<600;++step) {
        for(int k=0;k<3;++k) {
            int const i=roll(people);auto& p=players[i];
            switch(roll(12)) {
            case 0: case 1: case 2: case 3: {
                if(!online[i] || p.dimension!=&over) break;
                int const c=i*gap+8;
                if(!over.source.blocks.contains({c,0,8})) {if(idle[i]) pad(over,i); else break;}
                bool const may=active && p.op && queue.size()<32;
                auto const before=queue.size();
                hit(p,c,0,8);
                assert(queue.size()==before+(may?1:0));
                if(may) {idle[i]=false;++t.starts;}
                break;
            }
            case 4: p.op=!p.op;t.revoked+=!p.op;break;
            case 5:
                if(online[i]) {std::erase(level.players,&p);++t.left;}
                else {p.id={nextId++};p.dimension=&over;p.dim=0;level.players.push_back(&p);}
                online[i]=!online[i];break;
            case 6:
                if(p.dimension==&over) {p.dimension=&nether;p.dim=1;} else {p.dimension=&over;p.dim=0;}
                ++t.moved;break;
            case 7: if(!roll(6)) {tickLevel(other);allIdle();assert(queue.empty());++t.switched;} break;
            case 8: if(!roll(4)) {
                assert(disable() && queue.empty() && !hooks && bus.list.empty());allIdle();
                for(int again=roll(3);again-->0;) assert(disable());
                assert(enable() && enable());++t.toggles;} break;
            case 9: if(!roll(6)) {bus.publish(ll::event::ServerStoppingEvent{});assert(queue.empty());allIdle();++t.stops;} break;
            default: break;
            }
        }
        // A reconnect under a new ID or lost right ends that player's chain at the next tick.
        for(int i=0;i<people;++i) {
            last[i]=padCount(over,i);
            bool owns=false;
            for(auto const& c:queue) owns|=online[i] && c.actor==players[i].id.rawID;
            if(!owns || !online[i] || !players[i].op || players[i].dimension!=&over) idle[i]=true;
        }
        tickLevel(level);++t.ticks;
        for(int i=0;i<people;++i) {
            auto const now=padCount(over,i);
            assert(now<=last[i]);
            if(idle[i]) assert(now==last[i]);
            removed+=last[i]-now;
        }
        assert(queue.size()<=32 && hooks==1 && bus.list.size()==2);
        assert(nether.source.blocks.size()==netherBlocks);
        for(int i=0;i<people;++i) assert(over.source.blocks.contains({i*gap+8,301,8}));
        assert(Block::drops==removed);
    }
    t.removed+=removed;
    assert(disable() && queue.empty() && !hooks && bus.list.empty());
}
// A waiting tick should not have to copy each chain's visited blocks.
void waitingTick() {
    with(profile(10,10000));
    Level level;Dimension d;Player p;join(p,level,d,1);
    for(int i=0;i<32;++i) {
        pad(d,i);
        hit(p,i*gap+8,0,8);
    }
    assert(queue.size()==32);
    for(int i=0;i<41;++i) tickLevel(level);
    auto const before=allocations;
    auto const removed=level.destroyed;
    for(int i=0;i<9;++i) tickLevel(level);
    auto const used=allocations-before;
    assert(queue.size()==32 && removed==level.destroyed && removed>0);
    assert(used<9*128);
    std::cout<<"32 chains, 9 waiting ticks, "<<used<<" allocations\n";
    assert(disable());
}
int stress() {
    waitingTick();
    Totals t;
    for(unsigned seed=0;seed<64;++seed) run(seed,t);
    std::cout<<"seeds 64 ticks "<<t.ticks<<" starts "<<t.starts<<" removed "<<t.removed<<" revoked "<<t.revoked<<" left "<<t.left
        <<" moved "<<t.moved<<" world switches "<<t.switched<<" toggles "<<t.toggles<<" stops "<<t.stops<<"\n";
    assert(t.starts>1000 && t.removed>10000 && t.revoked && t.left && t.moved && t.switched && t.toggles && t.stops);
    return 0;
}

}
int main() {
    auto const folder=fs::temp_directory_path()/"fpp-host-stress-regression";
    if(!fs::create_directory(folder)) {std::cerr<<"Test folder already in use: "<<folder<<'\n';return 1;}
    ll::mod::NativeMod::current()->dir=folder;file=folder/"collapse.json";
    int const result=stress();
    assert(fs::remove(file) && fs::remove(folder));
    return result;
}
