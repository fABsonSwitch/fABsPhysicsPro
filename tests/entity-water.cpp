#ifdef NDEBUG
#undef NDEBUG
#endif
#include "EntityWater.h"
#include "BoatRegistry.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

namespace w=physics_pro::waterline;
namespace ocean=physics_pro::classic;
namespace {
constexpr std::uintptr_t world=9;
constexpr w::Result up{true,true,1.},down{true,false,-1.};
bool near(double a,double b) { return std::abs(a-b)<1.e-11; }

void contact() {
    physics_pro::enableBoats();
    auto const* api=fABsPhysicsPro_GetWaveApi(FPP_WAVE_ABI_V1);
    assert(api);
    ocean::OceanMask mask;
    mask.update(0,0,62,8,[](int,int,int){return 32;});
    assert(mask.ready());
    auto wave=ocean::initialState;
    auto sample=[&](double y) {
        return w::sampleLayer({-1.25,y,2.125},mask,mask.column(-2,2),api,wave,0,0);
    };
    wave.ocean_time=4.;
    auto const trough=sample(62.);
    assert(trough.inRange && !trough.submerged && near(trough.offset,-3.964334732118546));
    wave.ocean_time=1.;
    auto const swimming=sample(60.);
    assert(swimming.inRange && swimming.submerged && swimming.offset>0.);
    auto const above=sample(69.);
    assert(!above.inRange);
    w::EntityWater<3> actors;
    actors.begin(world);
    assert(actors.observe(1,trough));
    assert(actors.observe(2,swimming));
    assert(!actors.observe(3,above)); // No prior state to relax.
    assert(actors.finish()==2);
    auto a=actors.read(world,1),b=actors.read(world,2);
    assert(a && a->airborne && near(a->heave.current,-.03895));
    assert(b && !b->airborne && near(b->heave.current,.1446));
    assert(near(b->heave.interpolated(.5f),.0723));
    w::Point eye{1,64,1};
    assert(near(b->heave.align(eye,.5f,true).y,64.0723));
    assert(near(b->heave.align(eye,.5f,true,true).y,64.));
    assert(near(b->heave.cullingOffset(),.1446));
    physics_pro::disableBoats();
}

void lifecycle() {
    w::EntityWater<3> actors;
    assert(!actors.observe(1,up));
    actors.begin(world);
    constexpr auto large=std::numeric_limits<std::uint64_t>::max();
    assert(!actors.observe(0,up));
    assert(!actors.observe(7,{true,true,std::numeric_limits<double>::infinity()}));
    assert(actors.observe(large,up));
    assert(actors.observe(1,down));
    assert(!actors.observe(1,up)); // No duplicate integration.
    assert(actors.observe(7,up));
    assert(!actors.observe(9,up));
    assert(!actors.read(world,large));
    assert(actors.finish()==3 && actors.finish()==3);
    assert(!actors.read(world+1,large));
    assert(actors.read(world,1)->airborne && !actors.read(world,7)->airborne);
    assert(actors.read(world,large)->displaced());
    actors.begin(world,true);
    assert(actors.observe(large,down));
    assert(near(actors.read(world,large)->heave.current,.1446)); // Old publication.
    assert(actors.finish()==1);
    assert(!actors.read(world,1) && !actors.read(world,7));
    auto const snap=actors.read(world,large);
    assert(snap && !snap->airborne && near(snap->heave.previous,.1446) && snap->heave.current==-1.);
    actors.begin(world);
    assert(actors.observe(large,down));
    actors.finish();
    // Sticky still advances velocity. Returning to smooth motion must retain it.
    assert(near(actors.read(world,large)->heave.current,-.940948));
    actors.begin(world+1);
    assert(!actors.read(world,large));
    assert(actors.observe(large,down));
    actors.finish();
    assert(actors.read(world+1,large)->heave.previous==0.);
    actors.clear();
    assert(!actors.read(world+1,large) && !actors.observe(1,up));
}

void leavingWater() {
    w::EntityWater<> actors;
    actors.begin(world);
    assert(actors.observe(8,up));
    actors.finish();
    int ticks=0;
    do {
        actors.begin(world);
        actors.observe(8,{});
        actors.finish();
        ++ticks;
        if(ticks==1) {
            auto frame=actors.read(world,8);
            assert(frame && near(frame->heave.previous,.1446) && frame->heave.current!=0.);
        }
        assert(ticks<2000);
    } while(actors.read(world,8));
    actors.begin(world);
    assert(actors.observe(8,down));
    actors.finish();
    assert(actors.read(world,8)->heave.previous==0.);
}

void concurrentReads() {
    w::EntityWater<2> actors;
    auto publish=[&](w::Result a,w::Result b) {
        actors.begin(world,true);
        assert(actors.observe(5,a) && actors.observe(3,b));
        actors.finish();
    };
    publish(up,down);
    publish(down,up);
    std::atomic_bool stop{},ready{};
    std::thread reader([&] {
        while(!stop.load()) {
            auto f=actors.read(world,5);
            assert(f && !f->airborne && std::abs(f->heave.current)==1.);
            assert(f->heave.previous==-f->heave.current);
            ready=true;
        }
    });
    while(!ready.load()) std::this_thread::yield();
    for(int i=0;i<1000;++i) i%2 ? publish(down,up) : publish(up,down);
    stop=true;
    reader.join();
}

void timing() {
    w::EntityWater<> actors;
    auto const start=std::chrono::steady_clock::now();
    for(int tick=0;tick<400;++tick) {
        actors.begin(world);
        for(unsigned i=256;i>0;--i) assert(actors.observe(i,tick%2 ? up : down));
        assert(actors.finish()==256);
        for(unsigned i=1;i<=256;++i) assert(actors.read(world,i));
    }
    double const ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::printf("400 x 256 synthetic observations and reads %.2f ms, table %zu bytes.\n",ms,sizeof(actors));
}
} // namespace

int main() {
    contact();
    lifecycle();
    leavingWater();
    concurrentReads();
    timing();
    std::puts("Entity water passed including real wave sampler, dry trough, swimming, sticky and publication.");
}
