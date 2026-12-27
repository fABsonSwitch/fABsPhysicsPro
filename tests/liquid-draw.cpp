#include "client/LiquidClient.h"
// An optional dev.131 SurfaceFilter class renamed LegacySurfaceFilter gives
// a complete baseline comparison. The plain test compares eager/deferred joins.
#if __has_include("LiquidDrawBaseline.h")
#include "LiquidDrawBaseline.h"
#else
namespace physics_pro::liquid {using LegacySurfaceFilter=SurfaceFilter;}
#endif
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdio>

namespace {
using namespace physics_pro::liquid;
using physics_pro::Vector;
struct Frame {
    std::vector<Instance> points;
    auto const& data() const {return points;}
    template<class F> void positions(F f) const {for(auto const& p:points) f(p);}
};
template<class Source> struct Eager {
    Source const& sim;
    TickTrail const& trail;
    template<class F> void positions(F f) const {sim.positions([&](Instance p){f(trail.joined(p));});}
};
bool same(double x,double y) {return std::bit_cast<uint64_t>(x)==std::bit_cast<uint64_t>(y);}
bool same(V a,V b) {
    for(int i=0;i<3;++i) if(std::bit_cast<uint32_t>(a[i])!=std::bit_cast<uint32_t>(b[i])) return false;
    return true;
}
struct Run {
    SurfaceFilter filter;
    LegacySurfaceFilter old;
    TickTrail history;
    std::vector<Billboard> left,right;
    std::vector<double> before,after;
    size_t total{},joins{},interior{},radiusWrites{};
    template<class F> static double time(F f) {
        auto const start=std::chrono::steady_clock::now();
        f();
        return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    }
    template<class Source> void check(Source const& sim,Vector eye,DrawOptions options) {
        left.clear();right.clear();
        DrawStats x{},y{};
        unsigned requests{};
        auto a=[&]{x=old.submit(Eager<Source>{sim,history},eye,options,[&](Billboard b){left.push_back(b);});};
        auto b=[&]{y=filter.submitWithHistory(sim,eye,options,[&](Billboard p){right.push_back(p);},
                                                [&](Instance p){++requests;return history.joined(p);});};
        if(before.size()%2) {before.push_back(time(a));after.push_back(time(b));}
        else {after.push_back(time(b));before.push_back(time(a));}
        assert(x.ready==y.ready && x.seen==y.seen && x.sent==y.sent && x.invalid==y.invalid);
        assert(x.distant==y.distant && x.surface==y.surface && x.interior==y.interior);
        assert(x.thinned==y.thinned && x.overBudget==y.overBudget && requests==y.sent);
        assert(left.size()==right.size() && right.size()==x.sent);
        RadiusWrites<uint32_t> codes;
        uint32_t current=0;
        for(size_t i=0;i<right.size();++i) {
            auto const& p=left[i];auto const& q=right[i];
            if(codes.changed(q.radiusCode)) {current=q.radiusCode;++radiusWrites;}
            assert(p.radiusCode==current);
            assert(p.id==q.id && p.radiusCode==q.radiusCode && same(p.delta,q.delta));
            assert(same(p.origin.x,q.origin.x) && same(p.origin.y,q.origin.y) && same(p.origin.z,q.origin.z));
        }
        total+=x.seen;joins+=requests;interior+=x.interior;
    }
    void report(char const* name) {
        std::sort(before.begin(),before.end());std::sort(after.begin(),after.end());
        auto const k=before.size()/2,h=before.size()*9/10;
        std::printf("%-10s %7zu inputs %6zu joins %6zu interior %zu radius writes  median %.2f -> %.2f us p90 %.2f -> %.2f us\n",
                    name,total,joins,interior,radiusWrites,before[k],after[k],before[h],after[h]);
    }
};
void stream(int mode) {
    Run r;
    Config cfg;cfg.capacity=3072;
    Solver solver(cfg);
    auto step=[&](){
        solver.enqueue({{0,1,0},Outlet::East,52});
        solver.advance([&](BlockKey k){
            return mode && (k.y<0 || (mode==2 && k.x>=3 && k.y<4))?Voxel::Solid:Voxel::Empty;
        },[](Contact,Vector){assert(false);});
    };
    for(int n=0;n<65;++n) step();
    for(int n=0;n<30;++n) {
        step();r.history.capture(solver);step();
        for(int repeat=0;repeat<5;++repeat) r.check(solver,{0,2,0},{});
    }
    r.report(mode==0?"air":mode==1?"floor":"wall");
}
void extremes(bool wide) {
    Run r;
    Frame first,second;
    Vector const eye{29999872.,-48,-29999872.};
    for(unsigned i=0;i<4096;++i) {
        double d=wide?13.01:.1;
        auto p=Vector{eye.x+(int(i%16)-8)*d,eye.y+(int(i/16%16)-8)*d,eye.z+(int(i/256)-8)*d};
        auto mid=Vector{p.x-.01,p.y-.01,p.z-.01};
        auto origin=Vector{p.x-.02,p.y-.02,p.z-.02};
        first.points.push_back({origin,mid,.09f,mixBits(i)});
        second.points.push_back({mid,p,.09f,mixBits(i)});
    }
    r.history.capture(first);
    std::reverse(second.points.begin(),second.points.end());
    DrawOptions o{1024,128.f,wide?.025f:.075f};
    for(int i=0;i<100;++i) r.check(second,eye,o);
    r.report(wide?"sparse":"dense");
    if(!wide) assert(r.interior>0);
    for(uint32_t budget:{0,1,379,4096,4097}) {
        o.budget=budget;
        r.check(second,eye,o);
    }
    second.points[0].position.x=std::numeric_limits<double>::quiet_NaN();
    second.points[1].radius=0;
    second.points.resize(200005,second.points[2]);
    r.check(second,eye,o);
    second.points.clear();r.check(second,eye,o);
}
}
int main() {
    RadiusWrites<float> radius;
    float variable=0.f;
    int writes=0;
    for(float x:{.1f,.1f,.1f,.10001f,.1f,.04f,.04f,.000001f}) {
        if(radius.changed(x)) {variable=x;++writes;}
        assert(variable==x);
    }
    assert(writes==5);
    for(int i=0;i<3;++i) stream(i);
    extremes(false);extremes(true);
}
