#ifdef NDEBUG
#undef NDEBUG
#endif
#include "Foam.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <vector>

using namespace physics_pro::foam;
namespace {
bool close(float a,float b) { return std::abs(a-b)<2.e-6f; }
void sampler() {
    std::vector<std::uint8_t> data(Volume::byteCount);
    data[0]=255;
    data[1]=64;
    Volume volume(data);
    assert(volume.valid());
    constexpr float x=.5f/256.f,z=.5f/16.f;
    auto p=volume(x,x,z);
    assert(p.r==1 && close(p.g,64.f/255.f));
    assert(volume(x+1,x-1,z+2).r==1);
    assert(volume(0,x,z).r==.5f && volume(x,0,z).r==.5f && volume(x,x,0).r==.5f);
    assert(volume(0,0,0).r==.125f && volume(1,1,1).r==.125f);
    assert(volume(x,x,z-1.f/16.f).r==0);
    assert(!volume(std::numeric_limits<float>::infinity(),0,0).r);
    Volume empty({});
    assert(!empty.valid() && !coverage({0,0,0,0,1,1,1,0},empty));
}

void coordinates() {
    Input p{10,-2,15,8,0,0,1,90};
    auto check=[&](float x,float z){
        int index=0;
        coverageWithSampler(p,[&](float u,float v,float t){
            constexpr float scale[]={.26f,.02f,.1f};
            assert(index<3 && close(u,x*scale[index]) && close(v,z*scale[index]));
            assert(close(t,.25f+.5f*index));
            ++index;
            return Pair{};
        });
        assert(index==3);
    };
    check(11,0); // The UV interpolation floor is 20 percent.
    p.weight=.25f;
    check(12.5f,3);
    p.weight=1;
    check(15,8);
}

void shading() {
    Input p{0,0,0,0,1,0,1,0};
    auto run=[&] {
        int i=0;
        return coverageWithSampler(p,[&](float,float,float){
            constexpr Pair values[]={{.8f,.7f},{.65f,.25f},{.55f,1.f}};
            assert(i<3);
            return values[i++];
        });
    };
    // Double-precision reference values for a fixed independent set of taps.
    assert(close(run(),.171829397f));
    p.pixelHeight=.41f; p.normalY=.87f;
    assert(close(run(),.243764649f));
    p.pixelHeight=1; p.normalY=1;
    assert(close(run(),.433673929f));
    p.pixelHeight=.82f; p.normalY=.95f; p.amount=.9f; p.opacity=.6f; p.distanceBlend=.5f;
    assert(close(run(),.315320283f));
    p.opacity=0;
    assert(run()==0);
    p.opacity=1; p.amount=0;
    assert(run()==0);
    p.amount=1; p.normalY=1; p.pixelHeight=2;
    auto saturated=coverageWithSampler(p,[i=0](float,float,float) mutable {
        return Pair{1.f,i++==0?1.f:0.f};
    });
    assert(saturated==.5f); // Saturation precedes distance falloff.
    p.pixelHeight=std::numeric_limits<float>::quiet_NaN();
    assert(run()==0);
}

void periodic() {
    std::vector<std::uint8_t> data(Volume::byteCount);
    constexpr std::size_t layerBytes=Volume::width*Volume::height*2;
    for(std::size_t i=0;i<data.size();i+=2) {
        auto layer=i/layerBytes;
        data[i]=std::uint8_t(128+layer*8);
        data[i+1]=std::uint8_t(layer*16);
    }
    Volume volume(data);
    Input p{0,0,0,0,.5f,.1f,.9f,45};
    float const first=coverage(p,volume);
    p.globalSeconds+=180;
    assert(!close(first,coverage(p,volume)));
    p.globalSeconds+=180;
    assert(close(first,coverage(p,volume)));
}
}

int main() {
    sampler();
    coordinates();
    shading();
    periodic();
    std::puts("Classic foam RG8, repeat filtering, phase, coverage, opacity and distance fade passed.");
}
