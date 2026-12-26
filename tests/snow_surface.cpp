#include "client/SnowSurface.h"
#include <cassert>
#include <iostream>
#include <map>
#include <set>
using namespace physics_pro::snow_surface;

int main(){
    for(int n:{2,4}) {
        std::map<Cell,FppSnowBlockV1> blocks;
        for(int x:{-1,0}){
            auto& b=blocks[{x,0,0}];
            b.resolution=static_cast<uint8_t>(n);
            for(int i=0;i<n*n*n;++i) b.density[i]=127;
        }
        auto read=[&](Cell p){
            return sample(p,n,[&](Cell key)->FppSnowBlockV1 const*{
                auto it=blocks.find(key);
                return it==blocks.end()?nullptr:&it->second;
            });
        };
        assert(read({-n,0,0})==127 && read({-n-1,0,0})==-127);
        for(bool round:{false,true}) for(bool smooth:{false,true}){
            std::map<std::pair<Point,Point>,int> edges;
            int count=0;
            for(auto const& [key,b]:blocks) {
                build(key,b.resolution,round,smooth,read,[&](Quad const& face){
                    ++count;
                    for(int i=0;i<4;++i) {
                        auto p=face[i].position, q=face[(i+1)%4].position;
                        auto a=face[i].normal;
                        assert(std::abs(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]-1)<1e-9);
                        assert(p[0]*a[0]+(p[1]-.5)*a[1]+(p[2]-.5)*a[2]>0);
                        ++edges[{p,q}];
                    }
                });
            }
            assert(count==10*n*n);
            for(auto const& [edge,uses]:edges) {
                assert(uses==1);
                assert(edges.at({edge.second,edge.first})==1);
            }
        }
        auto plane=[](Cell p){return p[1]<0 ? 32:-96;};
        auto v=leaf({0,-1,0},n,true,plane);
        assert(v.position[1]==-.25/n && (v.normal==Point{0.,1.,0.}));
        assert(leaf({0,-1,0},n,false,plane).position[1]==0.);
        auto& b=blocks.at({-1,0,0});
        b.density[n*n*n-1]=-127;
        assert(read({-1,n-1,n-1})<0 && read({0,n-1,n-1})>0);
        bool dent=false;
        build({0,0,0},n,true,true,read,[&](Quad const& face){
            for(auto& pt:face) if(pt.position[0]<.5/n && pt.position[1]>.5 && pt.position[1]<1) dent=true;
        });
        assert(dent);
    }
    std::cout<<"Snow surface checks passed at 2 and 4 samples per axis.\n";
}
