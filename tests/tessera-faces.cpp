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
    pack::PendingFaces pending{};
    auto initial=pack::applyFaces(s,projected.data(),6,pending,lookup);
    assert(initial.mapped==1 && !initial.missing && !pending.due());
    assert(!pack::applyFaces(s,nullptr,6,pending,lookup).mapped);
    assert(!pack::applyFaces(s,projected.data(),7,pending,lookup).mapped);

    std::array<pack::Face,6> delayed{};
    for(uint8_t i=0;i<6;++i)delayed[i]={i,0,0,"ready"};
    delayed[1]={1,0,0,"late"};
    delayed[4]={4,0,0,"slow"};
    for(auto& t:s.tiles)t={{.1,.1},{.15,.15},2};
    int tick=0,ready=0,late=0,slow=0;
    auto cold=[&](std::string_view name,int)->draw::Tile{
        if(name=="ready"){++ready;return {{.5,.2},{.6,.3},0};}
        if(name=="late"){++late;if(tick>=3)return {{.6,.2},{.7,.3},0};}
        if(name=="slow"){++slow;if(tick>=16)return {{.7,.2},{.8,.3},0};}
        return {};
    };
    auto first=pack::applyFaces(s,delayed.data(),6,pending,cold);
    assert(first.mapped==4 && first.missing==2 && pending.mask==18);
    for(tick=1;tick<=96;++tick) {
        if(pending.due())pack::applyFaces(s,delayed.data(),6,pending,cold);
        assert(s.tiles[slots[1]].lo.u==(tick<3?.1:.6));
        assert(s.tiles[slots[4]].lo.u==(tick<31?.1:.7));
        for(auto const& t:s.tiles)assert(t.flip==2);
    }
    assert(!pending.mask && !pending.delay && ready==4 && late==3 && slow==6);
    // Missing on every side. Retain the native atlas and bound retries.
    auto miss=pack::applyFaces(s,delayed.data(),6,pending,lookup);
    assert(!miss.mapped && miss.missing==6 && pending.mask==63);
    int attempts=0;
    for(int frame=1;frame<=127;++frame)if(pending.due()){
        ++attempts;
        pack::applyFaces(s,delayed.data(),6,pending,lookup);
    }
    assert(attempts==11 && s.tiles[slots[4]].lo.u==.7);
    pending={};
    assert(!pending.due());
    puts("Tessera mapping, tint, geometry, fallback, partial recovery and retry bounds passed");
}
