#include "OceanSubdivision.h"
#include <cassert>
#include <iostream>
#include <set>
#include <utility>
namespace oq=physics_pro::ocean_quad;
namespace ts=physics_pro::tessellation;

static ts::Quad surface(float x,float y,float z) {
    return {{{{x+1,y,z+1},1},{{x+1,y,z},1},{{x,y,z},1},{{x,y,z+1},1}}};
}

int main() {
    oq::Patch patch;
    for(int l=1;l<=4;++l) for(int b=1;b<=4;++b) for(int r=1;r<=4;++r) for(int t=1;t<=4;++t) {
        ts::Levels levels{{l,b,r,t}};
        bool const any=l+b+r+t>4;
        assert(patch.build(levels)==any);
        if(!any) continue;
        assert(patch.count<=32);
        float area=0;
        std::array<std::set<float>,4> bounds{};
        for(size_t n=0;n<patch.count;++n) {
            auto const& q=patch.quads[n];
            float twice=0;
            for(int i=0;i<4;++i) {
                auto a=q[i],c=q[(i+1)%4];
                assert(a.u>=0 && a.v>=0 && a.u<=1 && a.v<=1);
                twice+=a.u*c.v-a.v*c.u;
                if(a.u==0) bounds[0].insert(a.v);
                if(a.v==0) bounds[1].insert(a.u);
                if(a.u==1) bounds[2].insert(a.v);
                if(a.v==1) bounds[3].insert(a.u);
            }
            assert(twice>0);
            area+=twice*.5f;
        }
        assert(std::abs(area-1.f)<1.e-5f);
        for(int i=0;i<4;++i) {
            assert(bounds[i].size()==size_t(levels.outer[i]+1));
            for(int j=0;j<=levels.outer[i];++j) assert(bounds[i].contains(float(j)/levels.outer[i]));
        }
    }
    assert(!patch.build({{1,5,2,3}}));
    oq::View a{{0,8,0},{true,64}},b{{0,8,63},{true,64}},off{};
    assert(oq::section(-1,-16,17)==oq::Cell({-16,-16,16}));
    assert(oq::band({},a)==2 && oq::band({},b)==1 && oq::band({},off)==0);
    assert(!oq::changed({},a,a) && oq::changed({},a,b) && oq::changed({},a,off));
    assert(!oq::changed({256,0,0},a,b));
    auto q=surface(8,8,8);
    assert(patch.build(oq::levels(q,{},a)) && patch.count==16);
    assert(!patch.build(oq::levels(q,{},off)));
    assert(!patch.build(oq::levels(q,{64,0,0},a)));
    for(int row=0;row<16;++row) {
        auto right=oq::levels(surface(15,8,float(row)),{},a);
        auto left=oq::levels(surface(0,8,float(row)),{16,0,0},b);
        assert(right.outer[2]==1 && left.outer[0]==1);
    }
    for(int x=0;x<15;++x) for(int z=0;z<16;++z) {
        auto left=oq::levels(surface(float(x),8,float(z)),{},b);
        auto right=oq::levels(surface(float(x+1),8,float(z)),{},b);
        assert(left.outer[2]==right.outer[0]);
    }
    for(auto& c:q) c.weight=0;
    assert(!patch.build(oq::levels(q,{},a)));
    std::array<uint32_t,4> rgba{0x80000000,0xa0ffffff,0x80000000,0xa0ffffff};
    assert(oq::color(rgba,ts::weights({.5f,.5f}))==0x91808080u);
    assert(oq::color(rgba,ts::weights({1.f,0.f}))==rgba[0]);
    assert(oq::fits(65528,4,0) && !oq::fits(65528,8,0));
    assert(!oq::fits(1024,4,1024) && !oq::fits(4096,size_t(-1),0));
    oq::Tracker tracking;
    std::array<oq::Cell,2> regions{};
    for(int i=0;i<64;++i) {
        tracking.note({0,0,0},a);
        tracking.note({16,0,0},a);
        tracking.note({-16,0,0},a);
        tracking.note({512,0,512},a);
        assert(!tracking.requests(a,regions));
    }
    std::set<oq::Cell> observed;
    for(int i=0;i<16;++i) {
        auto const n=tracking.requests(b,regions);
        assert(n<=2);
        for(size_t j=0;j<n;++j) assert(observed.insert(regions[j]).second);
    }
    assert(observed.size()==3);
    tracking.clear();
    for(int i=0;i<8;++i) assert(!tracking.requests(a,regions));
    std::cout<<"All 256 edge patterns, seams, LOD, channel interpolation and limits passed\n";
}
