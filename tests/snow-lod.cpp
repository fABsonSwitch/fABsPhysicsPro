#include "SnowTerrain.h"
#include "SnowTracks.h"
#include <cassert>
#include <iostream>
#include <map>
#include <vector>

namespace st=physics_pro::snow_terrain;
using st::Cell;
using st::Point;
using st::Quad;
using st::Input;
using Edge=std::pair<Point,Point>;
using Boundary=std::map<Edge,int>;
using Mesh=std::vector<Quad>;

static Mesh sheet(Cell block,st::Style style,int lod,int axis,int layers,st::SnowModulation const* noise) {
    int reads=0;
    Mesh result;
    auto read=[&](Cell p) {
        ++reads;
        return Input{p[axis]==block[axis] ? layers : 0};
    };
    bool const ok=st::buildBlock(block,style,read,[&](Quad const& q){result.push_back(q);},true,lod,noise);
    assert(ok && reads==27);
    return result;
}

static void edge(Boundary& shell,Point from,Point to) {
    assert(from!=to);
    if(!shell.erase({to,from})) {
        auto const added=shell.emplace(Edge{from,to},1);
        assert(added.second);
    }
}

static Boundary verify(Mesh const& mesh,int axis,int n,int lod,bool varied) {
    constexpr int counts[2][4]={{4,3,3,3},{16,12,8,7}};
    assert(mesh.size()==size_t(2*counts[n==4][lod]));
    int const u=(axis+1)%3,v=(axis+2)%3;
    double areas[2]{};
    Boundary shell;
    for(auto const& q:mesh) {
        double const sign=q[0].normal[axis]>0 ? 1. : -1.;
        for(int k=0;k<4;++k) {
            assert(q[k].normal[axis]*sign>0.);
            if(!varied) {
                assert(q[k].normal==q[0].normal);
                assert(q[k].position[axis]==q[0].position[axis]);
            }
            edge(shell,q[k].position,q[(k+1)%4].position);
        }
        for(int k=1;k<=2;++k) {
            auto const& a=q[0].position;
            auto const& b=q[k].position;
            auto const& c=q[k+1].position;
            double const det=(b[u]-a[u])*(c[v]-a[v])-(b[v]-a[v])*(c[u]-a[u]);
            assert(det*sign>0.);
            areas[sign>0.]+=std::abs(det)*.5;
        }
    }
    assert(areas[0]==1. && areas[1]==1.);
    assert(shell.size()==size_t(8*n));
    return shell;
}

static void seams(st::Style style,int axis,int layers,st::SnowModulation const* noise=nullptr) {
    Cell a{-17,15,-1};
    Cell b=a;
    ++b[(axis+1)%3];
    assert(st::sectionForBlock(a)!=st::sectionForBlock(b));
    int const n=style.resolution();
    Boundary left[4],right[4];
    for(int lod=0;lod<4;++lod) {
        left[lod]=verify(sheet(a,style,lod,axis,layers,noise),axis,n,lod,noise!=nullptr);
        right[lod]=verify(sheet(b,style,lod,axis,layers,noise),axis,n,lod,noise!=nullptr);
        assert(left[lod]==left[0] && right[lod]==right[0]);
    }
    // Every old/new pair during an asynchronous chunk rebuild.
    for(auto const& l:left) for(auto const& r:right) {
        auto shell=l;
        for(auto const& item:r) edge(shell,item.first.first,item.first.second);
        assert(shell.size()==size_t(12*n));
    }
}

static void protect(st::Style style) {
    Cell const p{-16,63,15};
    auto track=physics_pro::snowBlock(p,8,style.resolution());
    track.density[style.resolution()==2?7:63]=-45;
    for(int variant=0;variant<3;++variant) {
        auto read=[&](Cell k) {
            int const n=k[1]!=p[1] ? 0 : (variant==0 && k[0]<p[0] ? 0 : 8);
            if(variant==1) return Input{n,k==p ? &track : nullptr};
            if(variant==2 && k[0]>p[0] && k[2]>p[2]) return Input{1};
            return Input{n};
        };
        std::vector<std::pair<Point,Point>> reference;
        for(int lod=0;lod<4;++lod) {
            std::vector<std::pair<Point,Point>> mesh;
            auto emit=[&](Quad const& q){for(auto& v:q) mesh.emplace_back(v.position,v.normal);};
            assert(st::buildBlock(p,style,read,emit,true,lod));
            assert(!mesh.empty());
            if(!lod) reference=mesh;
            else assert(mesh==reference);
        }
    }
    for(int lod:{-1,0,1,2,3,4}) {
        int reads=0;
        auto read=[&](Cell)->std::optional<Input>{
            if(++reads==27) return {};
            return Input{8};
        };
        assert(!st::buildBlock(p,style,read,[](Quad const&){assert(false);},false,lod));
        assert(reads==(lod<0 || lod>3 ? 0 : 27));
    }
}

int main(){
    assert((st::sectionForBlock({-1,-16,-17})==Cell{-1,-1,-2}));
    for(int quality:{0,1}) {
        st::Style style{quality};
        st::SnowModulation const noise(style.resolution());
        for(bool rounded:{true,false}) {
            style.rounded=rounded;
            for(int layers=1;layers<=8;++layers) seams(style,1,layers,&noise);
            seams(style,0,8,&noise);
            seams(style,2,8,&noise);
        }
        double const interval=4./style.resolution();
        assert((st::lodCameraCell({-interval+.01,interval-.01,-interval},style)==Cell{0,0,-1}));
        assert((st::lodCameraCell({-interval-.01,interval,2.*interval},style)==Cell{-1,1,2}));
        for(float scale:{.5f,1.f,4.f}) {
            style.lodScale=scale;
            int level=0;
            for(double threshold:{130.,190.,300.}) {
                double r=threshold*scale/style.resolution();
                auto levelAt=[&](double x){return st::detailLevel({-1,0,0},{x-8.,8.,8.},style);};
                assert(levelAt(r-.01)==level && levelAt(r)==level && levelAt(r+.01)==level+1);
                ++level;
            }
        }
        for(bool smooth:{false,true}) for(bool rounded:{false,true}) {
            style.smooth=smooth;
            style.rounded=rounded;
            for(float thickness:{0.f,.27f,.5f}) {
                style.thickness=thickness;
                for(int layers=1;layers<=8;++layers) seams(style,1,layers);
                seams(style,0,8);
                seams(style,2,8);
                protect(style);
            }
        }
    }
    std::cout<<"Snow LOD: 4480 mixed section pairs including 640 noisy pairs, winding and area passed\n";
}
