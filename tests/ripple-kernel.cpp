#ifdef NDEBUG
#undef NDEBUG
#endif
#include "RippleKernel.h"
#include "WeatherScene.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>
#include <memory>

namespace r=physics_pro::ripple;
namespace {
constexpr r::Camera eye{0,64,0};
constexpr physics_pro::Vector testCenter{.25,62.9,.25};
constexpr auto all=[](FppRippleV1 const&){return true;};
bool close(float a,float b,float tolerance=2.e-6f) {return std::abs(a-b)<tolerance;}
auto frame() {
    auto f=std::make_unique<FppSurfaceFrameV1>();
    f->ripple_count=1;
    f->ripples[0]=physics_pro::entryRipple(testCenter,1.f);
    f->ripples[0].radius=1.f;
    return f;
}

void shapes() {
    auto radial=physics_pro::entryRipple(testCenter,1.f);
    auto rain=physics_pro::rainRipple(testCenter,.5f);
    auto boat=physics_pro::movementRipple(testCenter,1.f,.4,true);
    assert(r::valid(radial) && r::valid(rain) && r::valid(boat));
    // Independent double-precision references using the supplied constants.
    assert(close(r::profile(radial,0),-.904126645f));
    assert(close(r::profile(radial,.5f),.133848652f));
    assert(close(r::profile(radial,1.f),-.009381004f));
    assert(r::profile(radial,1.0001f)==0);
    assert(close(r::profile(rain,0),-.167749826f));
    assert(close(r::profile(rain,.25f),-.028143651f));
    assert(close(r::profile(boat,0),-.590449716f));
    assert(close(r::profile(boat,.75f),.028623641f));
    assert(r::profile(boat,1.f)==0 && r::profile(rain,1.f)==0);
    assert(r::propagation(64.f/2048)==.48f);
    assert(close(r::propagation(.5f),1.f/36));
    auto s=r::evolve({-1.22057097f,0},4.f*.133848652f*1.35f,0,.48f,1,true);
    assert(close(s.current,.271260305f) && close(s.previous,-1.22057097f));
    s=r::evolve({4,2},100,4,.48f,.25f,false);
    assert(s.current==1 && s.previous==.5f);
}

void surface() {
    auto field=[](float dx,float dz) {return .2f+dx*3.f-dz*2.f;};
    auto q=r::shade(.03125f,{},1.f,.5f,field);
    assert(close(q.height,.001f));
    assert(close(q.normal.x/q.normal.y,-3*.042f*.32f));
    assert(close(q.normal.z/q.normal.y,2*.042f*.32f));
    q=r::shade(.5f,{.6f,.8f,0},0,1,field);
    assert(close(q.normal.x/q.normal.y,.75f-3*.042f*.32f));
    q=r::shade(.5f,{.6f,.8f,0},-1,1,field);
    assert(!q.height && q.normal.x==.6f && q.normal.y==.8f);
    q=r::shade(.5f,{},1,1,[](float dx,float){return dx*.0001f;});
    assert(q.normal.x==0 && q.normal.y==1 && q.normal.z==0);
}

void propagation() {
    auto f=frame();
    r::Grid g(128);
    assert(g.texel()==.5f && !g.activeSteps());
    assert(g.advance(0,eye,*f,all)==1 && g.activeSteps()==479);
    auto q=g.sample(.25,.25);
    assert(close(q.height,-.0122057097f) && close(q.normal.y,1));
    assert(close(g.raw(.75,.25),.133848652f*1.35f));
    assert(g.advance(0,eye,*f,all)==0 && g.activeSteps()==479);
    float const expected=-1.22057097f*2*.991f+(4*.133848652f*1.35f+4*1.22057097f)/36.f;
    assert(g.advance(r::dt,eye,*f,all)==1);
    assert(close(g.raw(.25,.25),expected));
    assert(g.activeSteps()==478);
    auto steps=g.advance(99,eye,*f,all);
    assert(steps>=4 && steps<=5 && g.activeSteps()==478-steps);
    g.reset();
    assert(!g.activeSteps() && g.raw(.25,.25)==0);
    f->ripples[1]=f->ripples[0];
    f->ripple_count=2;
    g.advance(0,eye,*f,all);
    assert(close(g.raw(.25,.25),-2*1.22057097f));
    // Same world coordinates after a whole texel shift with no time advance.
    assert(g.advance(0,{.5,64,-.5},*f,all)==0);
    assert(close(g.raw(.25,.25),-2*1.22057097f));
    assert(g.advance(0,{.75,64,-.5},*f,all)==0);
    assert(close(g.raw(.5,.25),-1.22057097f+.133848652f*1.35f));
    assert(g.activeSteps()==479);
    assert(g.advance(0,{90,64,0},*f,all)==0 && g.raw(90,0)==0);
}

void filtering() {
    auto f=frame();
    r::Grid g(128);
    auto wet=[](FppRippleV1 const& p){return p.y>=62 && p.y<64;};
    f->ripples[0].y=100;
    assert(!g.advance(0,eye,*f,wet) && !g.activeSteps());
    ++f->sequence;
    f->ripples[0].y=62.9;
    f->ripples[0].x=std::numeric_limits<double>::quiet_NaN();
    assert(!g.advance(0,eye,*f,wet));
    ++f->sequence;
    f->ripples[0].x=31.75;
    assert(g.advance(0,eye,*f,wet)==1);
    assert(g.raw(32,.25)==0 && g.raw(33,.25)==0);
    assert(std::abs(g.raw(31.75,.25))<std::abs(g.raw(31.75,.25,r::Mode::FFT)));
    ++f->sequence;
    f->ripple_count=FPP_MAX_RIPPLES_V1+1;
    assert(!g.advance(10,eye,*f,wet) && g.activeSteps()==479);
    f->ripple_count=0;
    unsigned passes=1;
    for(int i=1;i<=480 && g.activeSteps();++i) {
        passes+=g.advance(i*r::dt,eye,*f,wet);
        assert(std::isfinite(g.raw(31.75,.25)));
    }
    assert(passes==480 && !g.activeSteps() && !g.raw(31.75,.25));
}

void timing() {
    r::Grid g(256);
    auto f=frame();
    auto const start=std::chrono::steady_clock::now();
    unsigned steps=0;
    for(int i=0;i<120;++i) {
        if(i%8==0) ++f->sequence;
        steps+=g.advance(i*r::dt,eye,*f,all);
    }
    double const ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::printf("256 square grid, %u fixed-camera CPU steps in %.2f ms.\n",steps,ms);
}

void fullSize() {
    r::Grid g(r::referenceResolution);
    auto f=frame();
    double const x=g.texel()/2;
    f->ripples[0].x=f->ripples[0].z=x;
    f->ripples[0].radius=g.texel()*2;
    auto const start=std::chrono::steady_clock::now();
    assert(g.advance(0,eye,*f,all)==1);
    assert(close(g.raw(x,x),-1.22057097f));
    assert(g.advance(r::dt,eye,*f,all)==1);
    assert(close(g.raw(x,x),.271260305f));
    double const ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::printf("2048 square reference grid, two fixed-camera CPU steps in %.2f ms.\n",ms);
}
}

int main() {
    shapes();
    surface();
    propagation();
    filtering();
    timing();
    fullSize();
    std::puts("Ripple profiles, slopes, propagation, sequencing, camera movement, filtering and expiry passed.");
}
