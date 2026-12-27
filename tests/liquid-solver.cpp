#include "LiquidSolver.h"
#include "LiquidSinkRipples.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <set>

using namespace physics_pro::liquid;
using physics_pro::Vector;
static bool close(float a,float b){return std::abs(a-b)<1.e-5f;}
static void queuedOutlets() {
    // v190b clips the *whole step* to its newest entries before dispatch.
    // The same retained requests must get the same slots and jitter seeds.
    auto air=[](BlockKey){return Voxel::Empty;};
    auto sink=[](Contact,Vector){assert(false);};
    for(uint32_t offset:{0u,2u,4u}) {
        Config cfg;cfg.capacity=5;cfg.gravity={};
        Solver all(cfg),last(cfg);
        auto compare=[&] {
            auto a=all.data(),b=last.data();
            assert(a.size()==b.size());
            for(size_t i=0;i<a.size();++i) {
                assert(a[i].identity==b[i].identity && a[i].life==b[i].life);
                assert((a[i].position-b[i].position).square()==0.f);
                assert((a[i].velocity-b[i].velocity).square()==0.f);
            }
        };
        if(offset) for(auto* s:{&all,&last}) {
            s->enqueue({{},Outlet::South,offset});
            s->advance(air,sink);
        }
        all.enqueue({{},Outlet::Up,4});
        all.enqueue({{},Outlet::West,3});
        all.enqueue({{},Outlet::Down,1});
        last.enqueue({{},Outlet::Up,1});
        last.enqueue({{},Outlet::West,3});
        last.enqueue({{},Outlet::Down,1});
        assert(all.advance(air,sink).admitted==8);
        assert(last.advance(air,sink).admitted==5);
        compare();
        for(auto* s:{&all,&last}) {
            s->enqueue({{},Outlet::East,1});
            s->advance(air,sink);
        }
        compare();
    }
}

int main() {
    queuedOutlets();
    auto air=[](BlockKey){return Voxel::Empty;};
    auto ignore=[](Contact,Vector){};
    Config config;
    auto const seed=batch({0,1,0},Outlet::Up,4,true).value();
    Solver single;
    assert(single.enqueue({{},Outlet::Up,1})==1);
    auto p=single.data()[0];
    assert(close(p.position.y,1.0594f) && p.life>=6 && p.life<9);
    assert(close((p.velocity.y/3.2f-.92f)/.16f,unitFloat(0x967a889bu)));
    auto const dy=(p.velocity.y-9.81f*.025f)*.025f;
    auto first=single.advance(air,ignore);
    assert(first.admitted==1 && !first.expired && close(single.data()[0].position.y,p.position.y+dy));
    assert(close(single.data()[0].life,p.life-.025f));
    single.positions([&](Instance instance){
        assert(close(instance.radius,1.62f*.075f));
        assert(close(float(instance.previous.y),p.position.y));
    });
    for(int i=0;i<360;++i) single.advance(air,ignore);
    assert(single.data().empty());
    config.gravity={};
    config.variance=0;
    config.lifetime=.1f;
    config.shrink=.05f;
    Solver shortLived(config);
    shortLived.enqueue({{},Outlet::Down,1});
    for(int i=0;i<3;++i) shortLived.advance(air,ignore);
    shortLived.positions([](Instance a){assert(close(a.radius,1.62f*.075f*.5f));});
    config.capacity=64;
    Solver small(config);
    assert(small.enqueue(seed)==128 && small.data().size()==64);
    assert(small.enqueue({{},Outlet::West,2})==2);
    assert(small.advance(air,ignore).retired==2);
    assert(!small.enqueue({{},Outlet(7),1}));
    bool invalid=false;
    try {Config c;c.capacity=0;Solver bad(c);} catch(std::invalid_argument const&) {invalid=true;}
    assert(invalid);
    Sources sources;
    FlowAudio audio;
    Hit const hit{{2,0,0},Outlet::Up};
    auto press=[&](bool down,bool sneak=true,bool stick=true) {
        return sources.input(down,false,sneak,stick,hit,{},{});
    };
    assert(press(true,false).change==Change::None);
    press(false);
    assert(press(true,true,false).change==Change::None);
    press(false);
    assert(press(true).change==Change::Added);
    assert(press(true).change==Change::None);
    assert((sources.active()[0].key==BlockKey{2,1,0}));
    Solver stream;
    auto accept=[&](Batch b){return stream.enqueue(b);};
    assert(sources.produce(4,audio,accept)==180 && audio.pendingCount()==180 && audio.activeCount()==2);
    int cues=0;
    auto play=[&](FlowCue c){assert(c.volume>0.f);++cues;};
    auto draw=[](){return .5f;};
    audio.advance(.025f,Backend::Ready,{},1.f,draw,play);
    assert(cues==2);
    stream.advance(air,ignore);
    assert(sources.produce(4,audio,accept)==52 && audio.pendingCount()==52);
    press(false);
    assert(sources.input(true,false,true,true,{},Vector{0,1.5,.5},Vector{1,0,0}).change==Change::Removed);
    assert(sources.active().empty() && !sources.produce(4,audio,accept));
    // Independent scalar double-precision evaluation of both pressure iterations.
    Config pairConfig;
    pairConfig.radius=.225f;
    Solver pair(pairConfig);
    pair.enqueue({{},Outlet::Up,2});
    auto a=pair.data()[0],b=pair.data()[1];
    pair.advance(air,ignore);
    auto const actual=pair.data()[0].position-pair.data()[1].position;
    auto const freeDelta=a.position-b.position+(a.velocity-b.velocity)*timeStep;
    double d=std::sqrt(double(freeDelta.square()));
    double const size=pairConfig.radius,h=size*.39/.145,ratio=size/.145;
    double const mass=1000.*std::pow(size*.205/.145,3.);
    auto density=[&](double r){return 315.*std::pow(h*h-r*r,3.)/(64.*std::numbers::pi*std::pow(h,9.));};
    assert(d<h);
    for(int j=0;j<2;++j) {
        double const grad=-45.*std::pow(h-d,2.)/(std::numbers::pi*std::pow(h,6.));
        double const rho=mass*(density(0)+density(d));
        double const lambda=std::clamp((1.-rho/1000.)/(2.*std::pow(mass/1000.*grad,2.)+120./(ratio*ratio)),
                                       -.1*ratio*ratio,.1*ratio*ratio);
        double const pressure=-.0025*ratio*ratio*std::pow(density(d)/density(.3*h),4.);
        d+=2.*std::clamp((2.*lambda+pressure)*grad*mass/1000.,-.12*h,.12*h);
    }
    assert(std::abs(std::sqrt(actual.square())-d)<1.e-5);
    assert(std::abs(actual.square()-freeDelta.square())>1.e-5);
    auto centerError=(pair.data()[0].position+pair.data()[1].position)-
                     (a.position+b.position+(a.velocity+b.velocity+V{0,-19.62f,0}*timeStep)*timeStep);
    assert(centerError.square()<1.e-9);
    Solver tight;
    tight.enqueue(seed);
    std::vector<V> free;
    for(auto const& q:tight.data()) free.push_back(q.position+(q.velocity+V{0,-9.81f,0}*timeStep)*timeStep);
    tight.advance(air,ignore);
    int shifted=0;
    for(size_t i=0;i<free.size();++i) {
        float const m=(tight.data()[i].position-free[i]).square();
        assert(m<=.049f*.049f);
        if(m>.000001f) ++shifted;
    }
    assert(shifted>80);
    for(auto type:{Voxel::Water,Voxel::Magma,Voxel::Missing}) {
        Solver sink;
        sink.enqueue(seed);
        int contacts=0;
        auto result=sink.advance([&](BlockKey k){return k.y==1?type:Voxel::Empty;},
            [&](Contact c,Vector p0){assert(c.type==type && c.key.y==1 && p0.y>1);++contacts;});
        assert(sink.data().empty() && result.water+result.magma+result.missing==128);
        assert(contacts==(type==Voxel::Missing?0:128));
    }
    Solver floorSolver;
    floorSolver.enqueue({{0,2,0},Outlet::Down,1});
    for(int i=0;i<80;++i) {
        floorSolver.advance([](BlockKey k){return k.y<=0?Voxel::Solid:Voxel::Empty;},ignore);
        assert(floorSolver.world(floorSolver.data()[0].position).y>=1.0539);
    }
    auto swept=collision::correct({1.5f,.5f,.5f},{-.25f,.5f,.5f},{{0,0,0},{1,1,1}},.05f);
    assert(swept.x<-.049f);
    SinkRipples ripples;
    ripples({{},Voxel::Water},{.1,1.,.6});
    ripples({{},Voxel::Water},{.9,1.,.4});
    ripples({{1,1,1},Voxel::Magma},{1,1,1});
    int recorded=0;
    auto layer=[](Vector point){assert(point.x==.5 && point.z==.5);return std::optional<int>(62);};
    auto emit=[&](FppRippleV1 e) {
        assert(e.y==62.8888888 && close(e.radius,.35f+.055f*std::sqrt(2.f)));
        assert(close(e.strength,-.16f-.085f*std::log(3.f)));
        ++recorded;
    };
    ripples.drain(layer,emit);ripples.drain(layer,emit);
    assert(recorded==1);
    {
        // Deaths at a full budget must not send new water over fresh particles.
        // Each step has its own lane, since identities can repeat.
        Config c;c.capacity=256;c.gravity={};c.lifetime=.1f;c.variance=1.2f;c.shrink=.05f;
        Solver run(c);
        constexpr int steps=400;
        auto count=[&] {
            std::vector<int> lanes(steps);
            for(auto const& q:run.data()) ++lanes.at(size_t(std::lround((run.world(q.position).z-.5)/12.)));
            return lanes;
        };
        int retired=0;
        uint32_t expired=0;
        for(int i=0;i<steps;++i) {
            auto const before=count();
            run.enqueue({{0,0,12*i},Outlet::East,16});
            auto const after=count();
            bool kept=false;
            for(int lane=0;lane<i;++lane) {
                // Nothing newer than a surviving lane may be lost.
                assert(!kept || before[lane]==after[lane]);
                retired+=before[lane]-after[lane];
                kept=kept || after[lane];
            }
            expired+=run.advance(air,ignore).expired;
        }
        assert(retired>500 && expired>500);
    }
    for(uint32_t n:{512,1024,2048,4096}) {
        Config c;c.capacity=n;
        Solver run(c);
        auto bench=std::chrono::steady_clock::now();
        int const loops=int(n/52)+8;
        for(int i=0;i<loops;++i) {
            run.enqueue({{0,0,0},Outlet::East,52});
            run.advance(air,ignore);
            if(i==loops-7) bench=std::chrono::steady_clock::now();
        }
        double cost=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-bench).count()/6.;
        assert(run.data().size()==n);
        for(auto const& q:run.data()) assert(q.velocity.square()<=576.01f && q.position.square()<1.e7f);
        std::cout<<n<<" particles, "<<cost<<" ms per 25 ms free-flow step\n";
    }
    std::cout<<"Liquid source, solver, pressure, floor, sink, audio, limits and lifetime tests passed\n";
}
