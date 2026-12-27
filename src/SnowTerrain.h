#pragma once
#include "client/SnowSurface.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>

namespace physics_pro::snow_terrain {
using namespace snow_surface;
using snow_surface::Cell;

struct Style {
    int quality=0;
    bool rounded=true, smooth=true, snowyGround=true;
    float thickness=0.f;
    float lodScale=4.f;

    int resolution() const {return quality==0 ? 2 : 4;}
    bool valid() const {
        return (quality==0 || quality==1) && thickness>=0.f && thickness<=0.5f &&
               std::isfinite(lodScale) && lodScale>0.f;
    }
    double offset() const {return rounded && smooth ? 0.5*thickness : 0.;}
    double cameraLimit(double original,double hitDistance) const {
        if(!valid() || !(hitDistance>=0. && hitDistance<=6.)) return original;
        double const margin=rounded && smooth ? thickness*(quality==0 ? 0.75 : 0.5) : 0.;
        return std::min(original,hitDistance*(0.9-margin));
    }
};

// Java thresholds are distances in voxel space to the 16-block section centre.
// The selector does not itself change topology. Keep a uniform grid across seams.
inline int detailLevel(Cell section,Point eye,Style style) {
    double d=0.;
    for(int i=0;i<3;++i) {
        double const delta=(section[i]*16.+8.-eye[i])*style.resolution();
        d+=delta*delta;
    }
    float const scale=style.lodScale*style.lodScale;
    float const squared=float(d);
    if(squared<=16900.f*scale) return 0;
    if(squared<=36100.f*scale) return 1;
    if(squared<=90000.f*scale) return 2;
    return 3;
}

// Bedrock's snow is a full block. Only snow_layer carries a variable layer count.
// snowyState denotes a verified equivalent of Java's SnowyBlock.SNOWY flag.
inline int layers(std::string_view name,int layerCount,bool snowyState,Style style) {
    if(name.starts_with("minecraft:")) name.remove_prefix(10);
    if(name=="snow_layer") return layerCount>=1 && layerCount<=8 ? layerCount : 0;
    if(name=="snow" || name=="powder_snow" || (style.snowyGround && snowyState)) return 8;
    return 0;
}

// Packed low nibble block light, high nibble sky. Discard only all-zero bytes.
// In Java getLight the step is one world block in each direction.
template<class Read>
uint8_t vertexLight(Cell block,Read const& read) {
    int low=0,high=0,count=0;
    for(int x=-1;x<=1;++x) for(int y=-1;y<=1;++y) for(int z=-1;z<=1;++z) {
        uint8_t const b=read(Cell{block[0]+x,block[1]+y,block[2]+z});
        if(!b) continue;
        low+=b&15;
        high+=b>>4;
        ++count;
    }
    return count ? uint8_t((low/count)|((high/count)<<4)) : uint8_t(0);
}

struct Input {
    int layers=0;
    FppSnowBlockV1 const* track=nullptr;
};

inline bool validTrack(FppSnowBlockV1 const* b,Cell p,int n,int count) {
    return b && b->x==p[0] && b->y==p[1] && b->z==p[2] && b->layers==count &&
           b->resolution==n && !b->reserved;
}

// An empty mesh is intentional only when the current track removed every
// voxel. Zero is solid. Reject stale tracks after the snow depth changes.
inline bool cleared(FppSnowBlockV1 const* b,Cell p,int n,int count) {
    return (n==2 || n==4) && count>0 && count<=8 && validTrack(b,p,n,count) &&
        std::all_of(b->density,b->density+n*n*n,[](int v){return v<0;});
}

// A one-voxel border can touch all 26 neighbours, including across a chunk edge.
// read returns nullopt for unloaded data, Input{} for a known non-snow block.
// No output is emitted until every required read succeeds.
template<class Read,class Emit>
bool buildBlock(Cell block,Style style,Read const& read,Emit&& emit,bool transferFloor=false) {
    if(!style.valid()) return false;
    for(auto x:block) if(x<-INT32_MAX/8 || x>INT32_MAX/8) return false;
    int const n=style.resolution();
    Cell const base{block[0]*n,block[1]*n,block[2]*n};
    std::array<int8_t,216> halo{};
    bool lowerFull=false,full=false,tracked=false,trackedAbove=false;
    auto index=[](int x,int y,int z){return size_t(x+1+6*(z+1+6*(y+1)));};
    auto lo=[&](int d){return d<0 ? -1 : d*n;};
    auto hi=[&](int d){return d>0 ? n+1 : (d<0 ? 0 : n);};
    for(int dx=-1;dx<=1;++dx) for(int dy=-1;dy<=1;++dy) for(int dz=-1;dz<=1;++dz) {
        Cell const p{block[0]+dx,block[1]+dy,block[2]+dz};
        std::optional<Input> const source=read(p);
        if(!source || source->layers<0 || source->layers>8) return false;
        if(p==block && !source->layers) return false;
        auto const* b=source->track;
        bool const changed=source->layers>0 && validTrack(b,p,n,source->layers);
        if(transferFloor && dx==0 && dz==0) {
            if(dy<0) lowerFull=source->layers==8;
            if(dy==0) {full=source->layers==8;tracked=changed;}
            if(dy>0) trackedAbove=changed;
        }
        for(int x=lo(dx);x<hi(dx);++x) for(int y=lo(dy);y<hi(dy);++y) for(int z=lo(dz);z<hi(dz);++z) {
            int const ix=x-dx*n,iy=y-dy*n,iz=z-dz*n;
            int const density=changed ? int(b->density[ix+n*(iz+n*iy)]) :
                              (source->layers>iy*(8/n) ? 127 : -127);
            halo[index(x,y,z)]=int8_t(density);
        }
    }
    auto sample=[&](Cell p){return int(halo[index(p[0]-base[0],p[1]-base[1],p[2]-base[2])]);};
    auto const thickness=style.offset();
    build(block,n,style.rounded,style.smooth,sample,[&](Quad face){
        for(auto& vertex:face) for(int i=0;i<3;++i)
            vertex.position[i]+=vertex.normal[i]*thickness;
        emit(face);
    },lowerFull && tracked,full && trackedAbove);
    return true;
}
}
