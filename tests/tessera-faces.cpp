#include "TesseraFaces.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace physics_pro::debris;
int main() {
    draw::Skin s;
    s.tint={.4,.4,.4};
    for(auto& t:s.tiles)t={{.1,.1},{.15,.15},2};
    auto lookup=[](std::string_view name,int v)->draw::Tile {
        if(name=="test" && v==3)return {{.5,.2},{.6,.3},0};
        return {};
    };
    constexpr unsigned slots[]{4,5,0,1,2,3};
    for(uint8_t i=0;i<6;++i) {
        pack::Face f{i,uint8_t(i%3),0xff3060ffu,"test#3"};
        assert(pack::apply(s,f,lookup));
        auto const& t=s.tiles[slots[i]];
        auto c=t.color(s.tint);
        assert(t.lo.u==.5 && t.flip==2);
        assert(i%3==0 ? c.x==.4 : i%3==1 ? c.z==1. : c.x==1. && c.z==48./255.);
    }
    for(auto name:{"test#-2","test#3a","test#","test#999999999999","missing",""}) {
        pack::Face f{0,0,0,{}};
        std::strcpy(f.texture,name);
        assert(!pack::apply(s,f,lookup) && s.tiles[4].lo.u==.5);
    }
    pack::Face bad{6,0,0,"test#3"};
    assert(!pack::apply(s,bad,lookup));
    bad.face=2;
    std::memset(bad.texture,'a',128);
    assert(!pack::apply(s,bad,lookup));
    std::array<pack::Face,6> projected{};
    pack::Quad q[2]{};
    for(int i=0;i<2;++i){
        q[i].normal[1]=1;
        q[i].pos[3]=float(i+1);
        q[i].pos[11]=1;
        std::strcpy(q[i].texture,i?"test#3":"unused");
    }
    pack::project(q,2,projected);
    assert(pack::apply(s,projected[3],lookup));
    assert(!projected[2].texture[0]);
    puts("Tessera face mapping, variant, tint, invalid input and geometry checks passed");
}
