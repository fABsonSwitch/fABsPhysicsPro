// Compares transition patches with the triangle list they are built from.
#include "OceanSubdivision.h"
#include <iostream>
#include <map>
#include <set>
#include <vector>
namespace oq=physics_pro::ocean_quad;
namespace ts=physics_pro::tessellation;
using P=std::pair<float,float>;
using Tri=std::array<P,3>;
static void check(bool ok,char const* what) { if(!ok) {std::cerr<<what<<"\n";std::exit(1);} }
static Tri canonical(ts::UV a,ts::UV b,ts::UV c) {
    Tri t{P{a.u,a.v},P{b.u,b.v},P{c.u,c.v}};
    std::rotate(t.begin(),std::min_element(t.begin(),t.end()),t.end()); // keeps the winding
    return t;
}
static float twice(ts::UV a,ts::UV b,ts::UV c) {return (b.u-a.u)*(c.v-a.v)-(b.v-a.v)*(c.u-a.u);}

int main() {
    size_t before=0,after=0,transitions=0;
    for(int l=1;l<=4;++l) for(int b=1;b<=4;++b) for(int r=1;r<=4;++r) for(int t=1;t<=4;++t) {
        ts::Levels const levels{{l,b,r,t}};
        oq::Patch patch;
        bool const built=patch.build(levels);
        check(built==(l+b+r+t>4),"Build result");
        if(!built || (l==r && b==t)) continue;
        ++transitions;
        ts::Topology grid;
        check(grid.build(levels),"Topology");
        std::multiset<Tri> expected,drawn;
        for(int i=0;i<grid.indexCount;i+=3)
            expected.insert(canonical(grid.uv[grid.indices[i]],grid.uv[grid.indices[i+1]],grid.uv[grid.indices[i+2]]));
        // 0-2 is the renderer diagonal assumed for an exact match. With the
        // other one the surface still has to be covered once, with no gap.
        float area=0;
        std::map<std::pair<P,P>,int> edges;
        for(size_t i=0;i<patch.count;++i) {
            auto const& q=patch.quads[i];
            bool const single=q[2].u==q[3].u && q[2].v==q[3].v;
            drawn.insert(canonical(q[0],q[1],q[2]));
            if(!single) drawn.insert(canonical(q[0],q[2],q[3]));
            auto other=[&](int a,int c,int d) {
                float const s=twice(q[a],q[c],q[d]);
                check(s>0,"Flipped or empty triangle on the other diagonal");
                area+=s*.5f;
                for(auto [x,y]:{std::pair{a,c},std::pair{c,d},std::pair{d,a}})
                    ++edges[{P{q[x].u,q[x].v},P{q[y].u,q[y].v}}];
            };
            other(0,1,2+single);
            if(!single) other(1,2,3),other(0,1,3);
            if(!single) { // other(0,1,2) above was only a winding check
                area-=twice(q[0],q[1],q[2])*.5f;
                for(auto [x,y]:{std::pair{0,1},std::pair{1,2},std::pair{2,0}}) --edges[{P{q[x].u,q[x].v},P{q[y].u,q[y].v}}];
            }
        }
        check(expected==drawn,"Triangles differ from the source topology");
        check(std::abs(area-1.f)<1.e-5f,"Area");
        for(auto const& [edge,n]:edges) {
            if(!n) continue;
            check(n==1,"Edge drawn twice");
            auto const& [a,c]=edge;
            bool const outside=(a.first==c.first && (a.first==0 || a.first==1)) ||
                               (a.second==c.second && (a.second==0 || a.second==1));
            auto const back=edges.find({c,a});
            check(outside || (back!=edges.end() && back->second==1),"Open interior edge");
        }
        before+=size_t(grid.indexCount)/3;
        after+=patch.count;
    }
    check(after<before,"No triangles were paired");
    std::cout<<transitions<<" transition patterns keep every triangle, "<<before<<" quads became "<<after<<"\n";
}
