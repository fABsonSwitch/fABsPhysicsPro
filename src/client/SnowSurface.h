#pragma once
#include "SnowApi.h"
#include <array>
#include <cmath>
#include <utility>

namespace physics_pro::snow_surface {
using Cell = std::array<int,3>;
using Point = std::array<double,3>;
struct Vertex { Point position{}, normal{}; };
using Quad = std::array<Vertex,4>;

inline int blockAt(int i,int n) {
    return i/n - int(i%n<0);
}

// Snapshot samples are x-fast, then z, then y. Use floor division on both
// sides of the origin so a shared border always sees the same voxel.
template<class Find>
int sample(Cell v,int n,Find const& find) {
    Cell key{};
    for(int a=0;a<3;++a) {
        key[a]=blockAt(v[a],n);
        v[a]-=key[a]*n;
    }
    auto const* b=find(key);
    if(!b || b->resolution!=n) return -127;
    return b->density[v[0]+n*(v[2]+n*v[1])];
}

inline bool normalize(Point& p) {
    auto length=std::sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);
    if(length==0) return false;
    for(auto& c:p) c/=length;
    return true;
}

// v190b DualContouring.constructLeafNode. Corner bits are X=4, Y=2, Z=1.
// Smooth vertices average the zero crossings. Cube mode uses the cell centre.
template<class Read>
Vertex leaf(Cell origin,int n,bool rounded,Read const& read) {
    std::array<int,8> d{};
    Vertex v;
    for(int i=0;i<8;++i) {
        Cell p=origin;
        for(int a=0;a<3;++a) p[a]+=int((i&(4>>a))!=0);
        d[i]=read(p);
        for(int a=0;a<3;++a) v.normal[a]+=(i&(4>>a))?-d[i]:d[i];
    }
    int crossings=0;
    if(rounded) for(int a=0;a<3;++a) {
        int bit=4>>a;
        for(int i=0;i<8;++i) {
            if(i&bit) continue;
            int lo=d[i], hi=d[i|bit];
            if((lo<0)==(hi<0)) continue;
            ++crossings;
            for(int c=0;c<3;++c)
                v.position[c]+=c==a ? double(lo)/(lo-hi) : double((i&(4>>c))!=0);
        }
    }
    for(int a=0;a<3;++a) {
        double delta=crossings ? v.position[a]/crossings : .5;
        v.position[a]=(origin[a]+.5+delta)/n;
    }
    normalize(v.normal);
    return v;
}

// Each solid sample owns only edges facing air. A neighbour lookup must
// include the one-voxel halo, including unchanged snow and solid substrate.
template<class Read,class Emit>
void build(Cell block,int n,bool rounded,bool smooth,Read const& read,Emit&& emit,
           bool includeFloor=false,bool deferTop=false) {
    if(n!=2 && n!=4) return;
    // At most 125 dual cells per block. Reuse corner positions across faces.
    std::array<Vertex,125> vertices{};
    std::array<bool,125> valid{};
    Cell base{block[0]*n,block[1]*n,block[2]*n};
    auto vertex=[&](Cell p)->Vertex const& {
        int index=(p[0]-base[0]+1)+5*((p[1]-base[1]+1)+5*(p[2]-base[2]+1));
        if(!valid[index]) {
            vertices[index]=leaf(p,n,rounded,read);
            valid[index]=true;
        }
        return vertices[index];
    };
    for(int x=0;x<n;++x) for(int y=includeFloor?-1:0;y<n;++y) for(int z=0;z<n;++z) {
        Cell p{base[0]+x,base[1]+y,base[2]+z};
        if(read(p)<0) continue;
        for(int axis=0;axis<3;++axis) for(int sign:{-1,1}) {
            // A covered block may have no Bedrock top face. Its exposed floor
            // can be extracted from the layer's lower halo without reading y=-2.
            if(y<0 && (axis!=1 || sign!=1)) continue;
            if(deferTop && y==n-1 && axis==1 && sign==1) continue;
            auto next=p;
            next[axis]+=sign;
            if(read(next)>=0) continue;
            auto q=p;
            if(sign<0) --q[axis];
            int u=(axis+1)%3, v=(axis+2)%3;
            if(sign<0) std::swap(u,v);
            Quad face;
            face[0]=vertex(q);
            --q[u]; face[1]=vertex(q);
            --q[v]; face[2]=vertex(q);
            ++q[u]; face[3]=vertex(q);
            Point normal{};
            for(int a=0;a<3;++a) {
                int b=(a+1)%3,c=(a+2)%3;
                auto diff=[&](int i,int j,int k){return face[i].position[k]-face[j].position[k];};
                normal[a]=diff(2,0,b)*diff(3,1,c)-diff(2,0,c)*diff(3,1,b);
            }
            if(!normalize(normal)) continue;
            for(auto& vert:face) if(!smooth || vert.normal==Point{}) vert.normal=normal;
            emit(face);
        }
    }
}
}
