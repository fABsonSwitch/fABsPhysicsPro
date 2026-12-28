#include "SmokeDiscovery.h"
#include "Fire.h"
#include <cassert>
#include <iostream>
#include <random>

int main() {
    using namespace physics_pro::smoke;
    NearbySources nearby;
    std::mt19937 random(881);
    auto coordinate=[&] {return (int(random()%256)-128)*.25;};
    for(size_t count : {0,1,15,16,512,1025,32768}) {
        std::vector<Source> sources;
        for(size_t i=0;i<count;++i)
            sources.push_back({i%2?Kind::Blaze:Kind::Campfire,{coordinate(),coordinate(),coordinate()}});
        nearby.begin(sources,256);
        auto check=[&](Vec p) {
            bool any=false;
            for(auto const& s:sources) {
                auto center=s.kind==Kind::Campfire?s.p+Vec{.5,.75,.5}:s.p;
                if((p-center).sq()<=2.25) {any=true;break;}
            }
            assert(nearby.contains(p)==any);
        };
        for(int i=0;i<300;++i) check({coordinate(),coordinate(),coordinate()});
        if(count) for(double dx:{-1.5001,-1.5,0.,1.5,1.5001})
            check(sources.front().p+Vec{.5+dx,.75,.5});
    }
    for(unsigned tile=0;tile<66;++tile) {
        physics_pro::flames::FrameSprite s{{},{},2.,3.,1.,tile};
        if(tile<64) {
            assert(std::abs(s.drawnWidth()/s.width-(32-2*s.insetX())/31.)<1.e-9);
            assert(std::abs(s.drawnHeight()/s.height-(32-2*s.insetY())/31.)<1.e-9);
        } else {
            assert(s.drawnWidth()==s.width && s.drawnHeight()==s.height);
            assert(s.insetX()==s.inset() && s.insetY()==s.inset());
        }
    }
    std::cout<<"Smoke radius, fallback, signed cells, flame UV density and uncropped effects passed\n";
}
