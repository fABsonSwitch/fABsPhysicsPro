#include "RippleBridge.h"
#include "WeatherScene.h"
#include <cassert>
#include <iostream>

using namespace physics_pro;
using namespace physics_pro::ripple;

static float unorm(float x,int maximum) {
    return std::round(x*float(maximum))/float(maximum);
}
static int byte(float x) {return int(std::floor(x*255.f+0.5f));}

int main() {
    Vector const loc{0,62.9,0};
    auto const rain=rainRipple(loc,.25f);
    FppRippleV1 const examples[]{
        rain,entryRipple(loc,1.5f),
        movementRipple(loc,1.1f,.4,false),movementRipple(loc,1.5f,.15,true)
    };
    unsigned accepted=0;
    for(auto const& p:examples) for(uint64_t sequence:{0,1,126,127,128,129})
    for(uint32_t slot=0;slot<512;++slot) {
        auto const sig=marker(p,sequence,slot);
        assert(sig && sig->u>=0 && sig->u+1<2048 && sig->v>=0 && sig->v+1<2048);
        auto const& s=*sig;
        assert(byte(s.r)==251 && byte(s.g)==131+int(p.kind));
        assert(byte(s.a)==128+int(sequence%128));
        assert(std::abs(byte(s.b)/255.f+p.strength)<=0.5f/255.f+1.e-6f);
        for(int scale:{32767,65535}) {
            int writers=0;
            for(auto i:{0.f,1.f}) for(auto j:{0.f,1.f}) {
                auto const x=unorm((s.u+i)/2048.f,scale)*2048.f;
                auto const y=unorm((s.v+j)/2048.f,scale)*2048.f;
                int const u=int(std::round(x)),v=int(std::round(y));
                assert(std::abs(x-float(u))<=.16f && std::abs(y-float(v))<=.16f);
                assert(u/2==int(slot+512*(sequence%2)));
                assert(std::abs(float(v/2)/64.f-p.radius)<=.5f/64.f);
                if(u%2==0 && v%2==0) ++writers;
            }
            assert(writers==1);
        }
        ++accepted;
    }
    assert(!marker(rain,0,512));
    auto bad=rain;
    bad.radius=16;assert(!marker(bad,0,0));
    bad=rain;bad.strength=1;assert(!marker(bad,0,0));
    bad=rain;bad.softness=0.4f;assert(!marker(bad,0,0));
    bad=rain;bad.width=NAN;assert(!marker(bad,0,0));
    bad=rain;bad.reserved=1;assert(!marker(bad,0,0));
    std::cout<<accepted<<" impulse packets, both UV quantizers, single writer, sequence wrap and reject cases passed\n";
}
