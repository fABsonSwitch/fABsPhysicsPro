#include "RippleRelay.h"
#include <bit>
#include <cassert>
#include <iostream>
namespace r=physics_pro::ripple;
static int unpack(r::Marker m) {
    return int(std::round(m.b*255.f))*1024+int(m.v/2);
}
static double decode(int v,double center) {
    return center+std::remainder((v&8191)/64.-center,128.);
}
static void schedule() {
    // Mirror the shader's shared bitset reduction. Vary the lane order and
    // accepted population, including both banks and the high bit of each word.
    constexpr unsigned slots=2*FPP_MAX_RIPPLES_V1;
    static_assert(slots==1024);
    for(unsigned live=0;live<=slots;++live) {
        std::array<unsigned,slots/32> packets{};
        std::array<int,slots> heights{};
        for(unsigned pass=0;pass<128;++pass) {
            unsigned lane=(pass*59+live)%128;
            for(unsigned i=lane;i<slots;i+=128) {
                if((i*521+31)%slots>=live) continue;
                heights[i]=int((i*47+live)%384)-64;
                packets[i>>5]|=1u<<(i&31);
            }
        }
        double const eye=double(live%384)-63.25;
        r::LayerSet serial,parallel;
        for(unsigned i=0;i<slots;++i)
            if((i*521+31)%slots<live) serial.consider(int((i*47+live)%384)-64,eye);
        unsigned visited=0;
        for(unsigned word=0;word<packets.size();++word) {
            for(auto bits=packets[word];bits;bits&=bits-1u) {
                parallel.consider(heights[32*word+std::countr_zero(bits)],eye);
                ++visited;
            }
        }
        assert(visited==live && serial.count==parallel.count && serial.levels==parallel.levels);
    }
}
int main() {
    schedule();
    r::Camera p{-1,61.2,0};
    assert(!r::explosion(p,false) && !r::explosion(p,true,false));
    auto blast=r::explosion(p,true).value();
    assert(blast.radius==10 && blast.strength==-1 && blast.softness==.28f && blast.width==.42f);
    auto read=[](int,int y,int) {return (y==61||y==62||y==71||y==72)?8:0;};
    assert(r::resolve(blast,9.1,read)==62);
    blast.y=72.45;
    assert(r::resolve(blast,9.1,read)==72);
    blast.y=60;
    assert(!r::resolve(blast,9.1,read));
    blast.y=69;
    assert(!r::resolve(blast,9.1,read));
    blast.y=66;
    assert(r::resolve(blast,9.1,read)==62);
    assert(!r::resolve(blast,3.,read));
    assert(!r::resolve(blast,9.1,[&](int x,int y,int z){return y==65?-1:read(x,y,z);}));
    assert(!r::resolve(blast,9.1,[](int,int,int){return -1;}));
    auto col=[](int){return physics_pro::classic::OceanColumn{12};};
    assert(r::firstLayer(blast,9.1,std::array{72,62},col)==72);
    assert(r::firstLayer(blast,9.1,std::array{62,72},col)==62);
    r::LayerSet selected;
    for(int y:{100,63,61,61,70,59,72}) selected.consider(y,64);
    assert(selected.count==3 && selected.levels[0]==59 && selected.levels[1]==63 && selected.levels[2]==61);
    assert(!r::carrier(p,{0,0,0}));
    auto origin=r::carrier(p,{3,0,4}).value();
    assert(std::abs(origin.x-.2)<1e-6 && std::abs(origin.z-1.6)<1e-6);
    size_t count=0;
    for(int y=-64;y<=319;++y) for(int k=0;k<64;++k) {
        r::Camera eye{-29000000.+k*.001,double(y),-64.75};
        auto e=blast;
        e.y=y;e.x=eye.x-32.+k;
        e.z=eye.z+40.-1.25*k;
        auto packet=r::encodeRelay(e,y,k,k*8,eye).value();
        auto const x=unpack(packet.parts[1]),z=unpack(packet.parts[2]);
        assert(std::abs(decode(x,eye.x)-e.x)<=.007813 && std::abs(decode(z,eye.z)-e.z)<=.007813);
        assert((x>>13)+32*(z>>13)-64==y);
        assert(packet.parts[0].v==1280.f);
        for(auto part:packet.parts) {
            assert(part.u==2*((k%2)*512+k*8));
            assert(part.v>=0 && part.v<=2046 && std::round(255*part.a)==128+k);
        }
        ++count;
    }
    assert(!r::encodeRelay(blast,-65,4,1,p));
    assert(!r::encodeRelay(blast,62,4,512,p));
    assert(!r::encodeRelay(blast,62,4,1,{0,180,0}));
    assert(!r::encodeRelay(blast,62,4,1,{56,65,0}));
    std::cout<<count<<" relay triples, signed layers, blast filtering and active layers passed\n";
}
