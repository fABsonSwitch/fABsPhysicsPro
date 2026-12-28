#include "LiquidSurface.h"
#include <cassert>
#include <limits>
using namespace physics_pro::liquid;
using physics_pro::Vector;
struct Frame {
    std::vector<Instance> particles;
    template<class Draw> void positions(Draw&& draw) const {
        for(auto const& p:particles) draw(p);
    }
};
int main() {
    SurfaceFilter filter;
    Frame frame;
    std::vector<Billboard> packets;
    auto send=[&](Billboard v){packets.push_back(v);};
    assert(interiorThreshold(0)==UINT32_MAX && interiorThreshold(200000)==UINT32_MAX);
    assert(interiorThreshold(200001)==UINT32_MAX/2 && interiorThreshold(400001)==UINT32_MAX/3);
    Vector const eye{.1,.1,.1};
    frame.particles.push_back({{0,.1,.1},eye,.1215f,0});
    for(auto k:offsets) {
        auto p=Vector{.1+k.x*.2,.1+k.y*.2,.1+k.z*.2};
        frame.particles.push_back({p,p,.1215f,uint32_t(frame.particles.size())});
    }
    auto s=filter.submit(frame,eye,{6},send);
    assert(s.ready && s.seen==7 && s.sent==6 && s.overBudget==1 && s.surface==6 && s.interior==1);
    for(auto b:packets) assert(b.id>0 && b.radiusCode==249);
    s=filter.submit(frame,eye,{},send);
    assert(s.sent==7 && packets.back().id==0 && packets.back().delta.x==.1f);
    frame.particles.pop_back();
    s=filter.submit(frame,eye,{},send);
    assert(s.surface==6 && !s.interior);
    double const nan=std::numeric_limits<double>::quiet_NaN();
    frame.particles={{{nan,0,0},eye,.1f,1},{{},eye,0.f,2},{{},{nan,0,0},.1f,3},{{},{33,0,0},.1f,4},
                     {{-1.2,0,0},eye,.001f,5}};
    s=filter.submit(frame,eye,{},send);
    assert(s.invalid==2 && s.distant==1 && s.sent==2 && packets.back().delta.x==0.f);
    assert(packets[packets.size()-2].delta.x==0.f);
    assert(!filter.submit(frame,{nan,0,0},{},send).ready);
    frame.particles.assign(5000,Instance{{},{30000000,42,-30000000},.405f,42});
    s=filter.submit(frame,frame.particles.front().position,{5000},send);
    assert(s.sent==4096 && s.overBudget==904 && packets.back().radiusCode==829);
    frame.particles.resize(3072);
    for(uint32_t i=0;i<3072;++i) frame.particles[i].id=i;
    for(int repeat=0;repeat<2;++repeat) {
        packets.clear();
        s=filter.submit(frame,frame.particles.front().position,{1024},send);
        assert(s.sent==1024 && s.overBudget==2048 && packets.size()==1024);
        for(uint32_t i=0;i<1024;++i) assert(packets[i].id==i*3+1);
    }
    packets.clear();
    s=filter.submit(frame,frame.particles.front().position,{437},send);
    assert(s.sent==437 && s.overBudget==2635 && packets.front().id==3 && packets.back().id==3068);
    for(size_t i=1;i<packets.size();++i) {
        auto const gap=packets[i].id-packets[i-1].id;
        assert(gap==7 || gap==8);
    }
    s=filter.submit(frame,frame.particles.front().position,{0},send);
    assert(!s.sent && s.overBudget==3072);
    frame.particles.clear();
    s=filter.submit(frame,eye,{},send);
    assert(s.ready && !s.seen && !s.sent);
    for(unsigned i=0;i<12;++i) {
        Vector p{.11+.25*(i%4),.1,.1};
        frame.particles.push_back({p,p,i<4?.05f:.075f*1.62f,i});
    }
    for(unsigned quota=0;quota<=12;++quota) {
        unsigned cells=0,ids=0;
        auto stats=filter.submit(frame,eye,{quota},[&](Billboard b){
            assert(b.id<12 && !(ids&(1u<<b.id)));
            ids|=1u<<b.id;
            cells|=1u<<(b.id%4);
            if(quota<=4)assert(b.id>=4);
        });
        assert(stats.sent==quota && stats.overBudget==12-quota);
        if(quota>=4)assert(cells==15);
    }
    Solver solver;
    assert(solver.enqueue({{},Outlet::North,64})==64);
    solver.advance([](BlockKey){return Voxel::Empty;},[](Contact,Vector){});
    s=filter.submit(solver,eye,{},send);
    assert(s.sent==64 && s.surface+s.interior==64 && s.surface);
}
