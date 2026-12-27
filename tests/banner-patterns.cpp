#include "BannerPatterns.h"
#include "ClothBanner.h"
#include <cassert>
#include <cstdio>
namespace pat=physics_pro::cloth::banner::patterns;
namespace b=physics_pro::cloth::banner;
using pat::Vec;

static std::vector<uint8_t> fixture(bool flip){
    std::vector<uint8_t> result(512*512*4);
    auto set=[&](unsigned tile,unsigned x,unsigned y,unsigned value=255) {
        x+=64*(tile%8)+1;
        y+=64*(tile/8)+1;
        result[4*((flip?511-y:y)*512+x)+3]=uint8_t(value);
    };
    set(0,0,0);set(0,19,39);set(34,10,2);set(27,10,37);set(31,2,18);set(33,17,18);
    for(unsigned i=0;i<20;++i)set(1,i,0);
    set(2,15,0,128);
    set(2,10,0);
    return result;
}
static void layers() {
    std::array<uint8_t,2> ids{17,2},colors{1,4};
    auto sig=pat::identify(15,ids,colors);
    assert(sig && sig->count==2);
    assert(pat::identify(15,{},colors)->count==0);
    assert(!pat::identify(16,ids,colors));
    assert(!pat::identify(15,ids,{}));
    std::array<uint8_t,17> excess{};
    assert(!pat::identify(15,excess,excess));
    colors[0]=16;
    assert(!pat::identify(0,ids,colors));
    assert(pat::tile("item.banner.border")==1 && pat::tile("stripe_top")==34);
    assert(!pat::tile("unknown") && !pat::tile("base"));
    assert(pat::dye(0)==0x1d1d21 && pat::dye(15)==0xf9fffe);
    assert(pat::over(0,0xffffff,128)==0x808080);
    for(bool flip:{false,true}){
        auto pixels=fixture(flip);
        auto atlas=pat::Atlas::read(512,512,pixels);
        assert(atlas && atlas->bottomFirst==flip);
        assert(!pat::Atlas::read(256,512,pixels) && !pat::Atlas::read(512,512,{}));
        pat::Design design;
        assert(design.compose(*sig,std::array{1u,2u},*atlas));
        assert(design.color[10]==pat::dye(4) && design.color[8]==pat::dye(1));
        assert(design.color[15]==pat::over(pat::dye(1),pat::dye(4),128));
        assert(design.color[20]==pat::dye(15));
        assert(!design.compose(*sig,std::array{1u,0u},*atlas));
        assert(!design.compose(*sig,std::array{1u,3u},*atlas));
        assert(!design.compose(*sig,std::array{1u},*atlas));
        std::fill(pixels.begin(),pixels.end(),255);
        assert(!pat::Atlas::read(512,512,pixels));
    }
}

static void geometry() {
    b::Banner flag;
    assert(flag.initialize({-3,60,-13,b::Mount::Standing,4}));
    std::vector<pat::Vertex> vertices(12);
    b::Layer layer;
    assert(flag.draw(.5,{&layer,1},[&](auto const& t,Vec color,float alpha){
        for(auto const& v:t.vertices)vertices.push_back({v.position,v.normal,color,{.5,.5},alpha});
    }));
    pat::Design design;
    design.color.fill(pat::dye(1));
    design.color[0]=pat::dye(4);
    design.color.back()=pat::dye(15);
    auto first=vertices[12+5].position;
    auto last=vertices[12+127*6+1].position;
    assert(!design.paint(vertices,13));
    assert(design.paint(vertices,12));
    assert(vertices.size()==12+(128+16)*6 && vertices[0].color.sq()==0);
    auto near=[](Vec a,Vec b){return (a-b).sq()<1.e-16;};
    assert(near(vertices[12+5].position,first) && near(vertices[12+5].color,pat::tint(pat::dye(4))));
    assert(near(vertices[vertices.size()-5].position,last) && near(vertices.back().color,pat::tint(pat::dye(15))));
    double area=0.;
    for(size_t i=12;i<vertices.size();i+=6) {
        auto a=vertices[i].position,b=vertices[i+1].position,d=vertices[i+5].position;
        area+=std::sqrt((b-a).cross(d-a).sq());
    }
    assert(std::abs(area-1.28)<1.e-5);
}
int main(){
    layers();
    geometry();
    std::puts("Banner mask validation, dye order, layering, fallback and adaptive cloth geometry passed.");
}
