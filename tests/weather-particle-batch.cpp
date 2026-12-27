#include "WeatherParticleBatch.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>

using namespace physics_pro;
namespace wp=physics_pro::weather_particles;
double dot(wp::Axis a,wp::Axis b){return a.x*b.x+a.y*b.y+a.z*b.z;}
bool close(double a,double b) {return std::abs(a-b)<.00001;}
int main() {
    FppPrecipitationV1 p{21000002.3,81,-17000003.2,21000002.,82.,-17000003.,.23f,0xc8ffffff,FPP_RAIN,1};
    auto const seed=54127u;
    auto rain=wp::prepare(p,seed);
    assert(rain && rain->size==.23f && rain->argb==p.argb);
    assert(close(dot(rain->basis.right,rain->basis.right),1));
    assert(close(dot(rain->basis.up,rain->basis.normal),0));
    assert(close(dot(rain->basis.normal,rain->basis.right),0));
    assert(close(dot(rain->basis.right,{.3f,-1.f,-.2f}),-std::sqrt(1.13)));
    for(float t:{0.f,.375f,1.f}) {
        for(double side:{-1.,1.}) {
            Vector eye{21000002.+side*2,81,-17000003.+side*4};
            auto pose=wp::interpolate(*rain,eye,t);
            auto direct=precipitationPose(p,eye,t,{},float(wp::scramble(seed)>>8)/16777216.f);
            assert(direct && close(pose.world.x-eye.x,direct->x) && close(pose.world.y-eye.y,direct->y));
            auto q=wp::rotation(direct->rotation);
            assert(close(dot(q.normal,pose.basis.normal),1) && close(dot(q.right,pose.basis.right),1));
        }
    }
    p.age_ticks=21;
    assert(wp::prepare(p,seed)->u0==rain->u0);
    for(uint32_t kind:{FPP_RAIN,FPP_DUST,FPP_SNOW}) {
        p.kind=kind;
        for(uint32_t k=0;k<100;++k) {
            auto s=wp::prepare(p,k);
            assert(s && s->u0>=0 && s->v0>=0 && s->u1<=1 && s->v1<=1);
            assert(s->u1-s->u0==.125f && s->v1-s->v0==.25f);
            if(kind!=FPP_RAIN) assert(s->basis.normal.z==1);
        }
    }
    auto bad=p;
    bad.x=std::numeric_limits<double>::infinity();
    assert(!wp::prepare(bad,0));
    bad=p;bad.argb=0;
    assert(!wp::prepare(bad,0));
    p.kind=FPP_RAIN;
    std::vector<FppPrecipitationV1> particles(wp::population,p);
    std::vector<uint32_t> seeds(wp::population);
    for(size_t i=0;i<seeds.size();++i) seeds[i]=uint32_t(i);
    std::vector<wp::Row> frame;
    auto light=[](Vector)->std::optional<wp::Light>{return wp::Light{15,3,.86f};};
    assert(wp::collect(frame,{},{},light));
    assert(!wp::collect(frame,particles,{&seed,1},light));
    assert(wp::collect(frame,particles,seeds,light) && frame.size()==wp::population);
    assert(frame[0].light.sky==15 && frame[0].light.block==3 && frame[0].light.daylight==.86f);
    assert((frame.size()+wp::batchLimit-1)/wp::batchLimit==3);
    auto begin=std::chrono::steady_clock::now();
    for(unsigned pass=0;pass<100;++pass) {
        assert(wp::collect(frame,particles,seeds,light));
        assert(frame.size()==wp::population);
    }
    auto built=std::chrono::steady_clock::now();
    double sum=0;
    for(unsigned pass=0;pass<100;++pass) {
        for(auto const& row:frame) {
            auto pose=wp::interpolate(row,{21000000,75,-17000000},float(pass)/100);
            sum+=pose.world.y+pose.basis.normal.z;
        }
    }
    auto finished=std::chrono::steady_clock::now();
    std::printf("%zu rain items, %.3f ms prepare, %.3f ms interpolate, checksum %.2f\n",
        frame.size(),std::chrono::duration<double,std::milli>(built-begin).count()/100,
        std::chrono::duration<double,std::milli>(finished-built).count()/100,sum);
    particles.push_back(p);
    assert(!wp::collect(frame,particles,{},light));
}
