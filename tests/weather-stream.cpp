#undef NDEBUG
#include "WeatherParticleBatch.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
using namespace physics_pro;
namespace wp=weather_particles;

static void compare(wp::Row const& a,wp::Row const& b) {
    auto equal=[](auto u,auto v){return u.x==v.x && u.y==v.y && u.z==v.z;};
    assert(equal(a.previous,b.previous) && equal(a.delta,b.delta));
    assert(equal(a.basis.normal,b.basis.normal) && equal(a.basis.up,b.basis.up) && equal(a.basis.right,b.basis.right));
    assert(a.argb==b.argb && a.kind==b.kind && a.size==b.size && a.seed==b.seed);
    assert(a.light.sky==b.light.sky && a.light.block==b.light.block && a.light.daylight==b.light.daylight);
    assert(a.u0==b.u0 && a.u1==b.u1 && a.v0==b.v0 && a.v1==b.v1);
}

int main() {
    std::minstd_rand rng(42);
    auto unit=[&]{return std::generate_canonical<float,24>(rng);};
    WeatherScene scene;
    scene.begin(1);
    scene.extended(true);
    std::vector<FppPrecipitationV1> items;
    std::vector<uint32_t> seeds;
    std::vector<wp::Row> baseline,direct,prior;
    int tick=0;
    auto light=[&](Vector point)->std::optional<wp::Light>{
        if(point.y<64. || (tick>1 && (int(point.x)+tick)%9==0))return {};
        return wp::Light{uint8_t(int(point.y)%16),5,.83f};
    };
    auto buffered=[&] {
        scene.snapshot(items,seeds);
        assert(wp::collect(baseline,items,seeds,light));
    };
    auto stream=[&] {assert(wp::collect(direct,scene,light,prior));};
    auto verify=[&] {
        buffered();stream();
        assert(baseline.size()==direct.size());
        for(size_t i=0;i<direct.size();++i)compare(baseline[i],direct[i]);
    };
    verify();
    for(size_t i=0;i<wp::population;++i) {
        auto const kind=i%11==0?Precipitation::Snow:i%17==0?Precipitation::Dust:Precipitation::Rain;
        assert(scene.launch(kind,{655.+unit()*14.,62.+unit()*14.,-3550.+unit()*14.},
                            {unit()*.2,-unit()*1.6,unit()*.2},SurfaceConfig{},unit));
    }
    verify();
    assert(!direct.empty() && direct.size()<wp::population);
    auto advance=[&] {
        prior=direct;
        ++tick;
        scene.advance({662.,68.,-3543.},SurfaceConfig{},true,
            [](Vector,Vector p){return p.y<=64.?WeatherHit::Water:WeatherHit::None;},unit,[](Vector){});
        scene.beginReplayBirths(uint32_t(tick)*113u);
        for(int i=0;i<300 && size_t(scene.liveCount())<wp::population;++i)
            assert(scene.launch(Precipitation::Rain,{655.+unit()*14.,72.+unit()*4.,-3550.+unit()*14.},
                                {unit()*.2,-unit()*1.6,unit()*.2},SurfaceConfig{},unit));
        verify();
    };
    advance();
    auto measure=[&](auto run,auto& rows) {
        auto const start=std::chrono::steady_clock::now();
        double sum=0.;
        for(size_t i=0;i<100;++i) {
            run();
            sum+=rows.at(i).basis.normal.y;
        }
        auto const ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        std::printf("%.3f ms / frame, checksum %.6f\n",ms/100,sum);
    };
    std::printf("%zu rows, %zu bytes of staging removed per tick. Buffered, direct, direct, buffered\n",
        direct.size(),items.size()*(sizeof(FppPrecipitationV1)+sizeof(uint32_t)));
    measure(buffered,baseline);measure(stream,direct);measure(stream,direct);measure(buffered,baseline);
    for(int i=0;i<40;++i)advance();
    std::printf("Matched all published fields over %d simulated ticks with changing light and collisions\n",tick);
    auto const first=direct.front();
    scene.clearParticles();
    compare(first,direct.front());
    verify();
}
