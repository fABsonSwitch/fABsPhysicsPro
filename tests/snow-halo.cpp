#include "SnowHalo.h"
#include <cassert>
#include <iostream>
using namespace physics_pro::snow_terrain;
int main() {
    HaloCache cache;
    unsigned queries=0,reads=0;
    auto depth=[](Cell p){return int((unsigned(p[0])*43+unsigned(p[1])*5+unsigned(p[2]))%9);};
    auto load=[&](Cell p){++reads;return Input{depth(p),nullptr};};
    for(unsigned axis=0;axis<2;++axis) {
    unsigned const start=reads;
    cache.begin(13,25+axis,580,7);
    for(int z=-18;z<14;++z) for(int x=-20;x<12;++x)
        for(int dx=-1;dx<=1;++dx) for(int dy=-1;dy<=1;++dy) for(int dz=-1;dz<=1;++dz) {
            Cell const p{x+dx,79+dy,z+dz};
            Cell const sample=axis?Cell{p[2],p[1],p[0]}:p;
            assert(cache.read(sample,load).layers==depth(sample));
            ++queries;
        }
    // The 34-wide footprint displaces both edge pairs on each new row.
    assert(reads-start==34*34*3 + 31*4*6);
    }
    Cell const p{-1,80,-8};
    auto before=reads;
    cache.begin(1,1,1,1);
    cache.read(p,load);
    cache.begin(1,1,1,1);
    cache.read(p,load);
    cache.begin(2,1,1,1);cache.read(p,load);
    cache.begin(2,2,1,1);cache.read(p,load);
    cache.begin(2,2,2,1);cache.read(p,load);
    cache.begin(2,2,2,2);cache.read(p,load);
    assert(reads==before+5);
    auto replace=[](Cell){return Input{8,nullptr};};
    cache.begin(2,3,2,2);
    assert(cache.read(p,replace).layers==8);
    cache.read({31,80,24},load);
    assert(cache.read(p,load).layers==depth(p));
    std::cout<<queries<<" snow queries reduced to "<<before<<" reads. Region, edit, scene, tracks, negative aliases passed\\n";
}
