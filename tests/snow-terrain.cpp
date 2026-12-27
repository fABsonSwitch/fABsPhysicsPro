#include "SnowTerrain.h"
#include "SnowTracks.h"
#include <cassert>
#include <iostream>
#include <map>

namespace st=physics_pro::snow_terrain;
using st::Cell;
using st::Point;
using st::Quad;
using st::Input;

int main() {
    st::Style style;
    assert(style.valid());
    assert(st::layers("snow_layer",1,false,style)==1);
    assert(st::layers("minecraft:snow_layer",8,false,style)==8);
    assert(st::layers("minecraft:snow_layer",0,false,style)==0);
    assert(st::layers("minecraft:snow",2,false,style)==8);
    assert(st::layers("minecraft:powder_snow",0,false,style)==8);
    assert(st::layers("other:snow",0,false,style)==0);
    assert(st::layers("grass_block",0,false,style)==0);
    assert(st::layers("grass_block",0,true,style)==8);
    style.snowyGround=false;
    assert(st::layers("grass_block",0,true,style)==0);
    auto light=st::vertexLight({1,2,3},[](Cell p){
        if(p[0]==1) return uint8_t(0);
        return p[0]==0 ? uint8_t(0xe0) : uint8_t(0x0f);
    });
    assert(light==0x77);
    assert(st::vertexLight({},[](Cell){return uint8_t(0);})==0);
    int meshes=0;
    for(int q:{0,1}) {
        style.quality=q;
        int const n=style.resolution();
        assert(n==(q==0?2:4));
        auto lod=[&](double d){return st::detailLevel({-1,0,0},{-8.+4.*d/n,8.,8.},style);};
        assert(lod(130)==0 && lod(130.1)==1 && lod(190)==1 && lod(190.1)==2);
        assert(lod(300)==2 && lod(301)==3);
        for(bool rounded:{false,true}) for(bool smooth:{false,true}) for(int layers=1;layers<=8;++layers) {
            style.rounded=rounded;
            style.smooth=smooth;
            style.thickness=0.25f;
            bool const inflated=rounded && smooth;
            assert(style.offset()==(inflated ? 0.125 : 0.));
            double const near=inflated ? (q==0 ? 0.75 : 0.5)*0.25 : 0.;
            assert(style.cameraLimit(5.,3.)==3.*(0.9-near));
            assert(style.cameraLimit(2.,6.5)==2. && style.cameraLimit(2.,NAN)==2.);
            int reads=0,quads=0;
            std::map<std::pair<Point,Point>,int> edges;
            auto read=[&](Cell p){
                ++reads;
                return Input{(p[0]==-17 || p[0]==-16) && p[1]==-1 && p[2]==0 ? layers : 0};
            };
            auto emit=[&](Quad const& face){
                ++quads;
                for(unsigned i=0;i<4;++i) {
                    auto const& v=face[i];
                    for(auto c:v.position) assert(std::isfinite(c));
                    for(auto c:v.normal) assert(std::isfinite(c));
                    ++edges[{v.position,face[(i+1)%4].position}];
                }
            };
            bool const left=st::buildBlock({-17,-1,0},style,read,emit);
            bool const right=st::buildBlock({-16,-1,0},style,read,emit);
            assert(left && right && reads==54);
            int const occupied=(layers*n+7)/8;
            assert(quads==4*n*n+6*n*occupied);
            for(auto const& [key,count]:edges) {
                assert(count==1 && edges.at({key.second,key.first})==1);
            }
            ++meshes;
        }
        style.thickness=0.f;
        style.rounded=true;
        style.smooth=true;
        Cell const center{-16,0,15};
        auto track=physics_pro::snowBlock(center,8,n);
        for(auto& value:track.density) value=-127;
        int count=0;
        auto emit=[&](Quad const&){++count;};
        auto input=[&](Cell p){return p==center ? Input{8,&track} : Input{};};
        assert(st::buildBlock(center,style,input,emit) && count==0);
        assert(st::cleared(&track,center,n,8));
        assert(!st::cleared(nullptr,center,n,8));
        Cell const below{center[0],center[1]-1,center[2]};
        auto stacked=[&](Cell p){return p==below ? Input{8,nullptr} : input(p);};
        assert(st::buildBlock(center,style,stacked,emit,true) && count==n*n);
        count=0;
        assert(st::buildBlock(below,style,stacked,emit,true) && count==5*n*n);
        count=0;
        track.density[n*n*n-1]=0;
        assert(!st::cleared(&track,center,n,8));
        track.density[n*n*n-1]=-1;
        assert(st::cleared(&track,center,n,8));
        track.layers=7;
        assert(!st::cleared(&track,center,n,8));
        assert(st::buildBlock(center,style,input,emit) && count==6*n*n);
        count=0;
        track.layers=8;
        ++track.x;
        assert(st::buildBlock(center,style,input,emit) && count==6*n*n);
        count=0;
        auto missing=[&](Cell p)->std::optional<Input>{
            if(p==Cell{-15,1,16}) return {};
            return input(p);
        };
        assert(!st::buildBlock(center,style,missing,emit) && count==0);
        assert(!st::buildBlock({0,0,0},style,input,emit) && count==0);
        style.thickness=NAN;
        assert(!st::buildBlock(center,style,input,emit) && count==0);
        style.thickness=0;
    }
    std::cout<<meshes<<" paired snow meshes, signed seams, density, stale tracks, lighting, thickness and LOD passed\n";
}
