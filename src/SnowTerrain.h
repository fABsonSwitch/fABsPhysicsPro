#pragma once
#include "client/SnowSurface.h"
#include "SnowModulation.h"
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

inline Cell sectionForBlock(Cell block) {
    for(int& axis:block) axis=blockAt(axis,16);
    return block;
}

// WorldContouring checks loaded chunks on changes of this key. Java narrows
// toward zero here, including on the negative side of the origin.
inline Cell lodCameraCell(Point eye,Style style) {
    Cell cell{};
    for(int i=0;i<3;++i) {
        if(!std::isfinite(eye[i])) return {};
        cell[i]=int(std::clamp(eye[i]*(style.resolution()*.25),double(INT32_MIN),double(INT32_MAX)));
    }
    return cell;
}

// Java thresholds are distances in voxel space to the 16-block section centre.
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

namespace detail {
// Java uses 2^lod voxel strides and rebuilds its seam octree separately.
// A Bedrock terrain callback owns one block. Only reduce a planar, untracked
// sheet whose entire halo agrees. The boundary retains the fine grid even
// between two coarse blocks, so old and new section meshes can coexist.
template<class Sample,class Emit>
void flatFace(Cell block,int n,int axis,int plane,int sign,int lod,double offset,
              Style const* varied,Sample const& sample,Emit& emit) {
    int u=(axis+1)%3,v=(axis+2)%3;
    if(sign<0) std::swap(u,v);
    std::array<Vertex,25> cache{};
    uint32_t cached=0;
    auto vertex=[&](int a,int b) {
        if(varied) {
            // Simplify topology only. Every retained point still uses the
            // full-density zero crossing and normal, including the perimeter.
            int const i=a*5+b;
            if(!(cached&(1u<<i))) {
                Cell key{};
                key[axis]=block[axis]*n+plane-1;
                key[u]=block[u]*n+a-1;
                key[v]=block[v]*n+b-1;
                cache[i]=leaf(key,n,varied->rounded,sample);
                cached|=1u<<i;
            }
            return cache[i];
        }
        Vertex p{};
        p.normal[axis]=sign;
        p.position[axis]=block[axis]+double(plane)/n+offset*sign;
        p.position[u]=block[u]+double(a)/n;
        p.position[v]=block[v]+double(b)/n;
        return p;
    };
    // Ring starts at (0,0) in face space. The 0-2 diagonal of every quad
    // divides it into two positive-area triangles, even at a straight edge.
    auto ring=[&](int i,int width,int a=0,int b=0) {
        i%=4*width;
        if(i<width) return vertex(a+i,b);
        if(i<2*width) return vertex(a+width,b+i-width);
        if(i<3*width) return vertex(a+3*width-i,b+width);
        return vertex(a,b+4*width-i);
    };
    if(n==2 || lod==1) {
        for(int a=0;a<n;a+=2) for(int b=0;b<n;b+=2) {
            auto p=[&](int i){return ring(i,2,a,b);};
            emit(Quad{p(1),p(2),p(3),p(0)});
            emit(Quad{p(5),p(6),p(7),p(4)});
            emit(Quad{p(0),p(3),p(4),p(7)});
        }
    } else {
        auto p=[&](int i){return ring(i,4);};
        if(lod==2) {
            for(int i=0;i<16;i+=2) emit(Quad{p(i),p(i+1),vertex(2,2),p(i+15)});
        } else {
            for(int i=3;i<16;i+=4) emit(Quad{p(i),p(i+1),p(i+2),p(i+3)});
            emit(Quad{p(2),p(3),p(6),p(7)});
            emit(Quad{p(10),p(11),p(14),p(15)});
            emit(Quad{p(2),p(7),p(10),p(15)});
        }
    }
}

template<class Sample,class Emit>
bool flatSheet(Cell block,int n,int lod,double offset,std::array<int8_t,216> const& halo,
               Style const* varied,Sample const& sample,Emit& emit) {
    // Coordinates here include the padding voxel, so the first interior
    // sample of a column is at index 1 and the far halo starts at n+1.
    constexpr int step[]{1,36,6};
    for(int axis:{1,0,2}) {
        int const d=step[axis],u=step[(axis+1)%3],v=step[(axis+2)%3];
        bool uniform=true;
        for(int i=0;i<n+2 && uniform;++i) for(int j=0;j<n+2 && uniform;++j)
            for(int k=0;k<n+2;++k) if((halo[i*d+j*u+k*v]<0)!=(halo[i*d]<0)) {
                uniform=false;
                break;
            }
        if(!uniform) continue;
        for(int i=1;i<=n;++i) if(halo[i*d]>=0) {
            if(halo[(i-1)*d]<0) flatFace(block,n,axis,i-1,-1,lod,offset,varied,sample,emit);
            if(halo[(i+1)*d]<0) flatFace(block,n,axis,i,1,lod,offset,varied,sample,emit);
        }
        return true;
    }
    return false;
}
}

// A one-voxel border can touch all 26 neighbours, including across a chunk edge.
// read returns nullopt for unloaded data, Input{} for a known non-snow block.
// No output is emitted until every required read succeeds.
template<class Read,class Emit>
bool buildBlock(Cell block,Style style,Read const& read,Emit&& emit,bool transferFloor=false,int lod=0,
                SnowModulation const* modulation=nullptr,bool* reduced=nullptr) {
    if(reduced) *reduced=false;
    if(!style.valid() || lod<0 || lod>3) return false;
    for(auto x:block) if(x<-INT32_MAX/8 || x>INT32_MAX/8) return false;
    int const n=style.resolution();
    if(modulation && !modulation->matches(n)) return false;
    Cell const base{block[0]*n,block[1]*n,block[2]*n};
    std::array<int8_t,216> halo{};
    bool lowerFull=false,full=false,tracked=false,trackedAbove=false,hasTrack=false;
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
        hasTrack|=changed;
        if(transferFloor && dx==0 && dz==0) {
            if(dy<0) lowerFull=source->layers==8;
            if(dy==0) {full=source->layers==8;tracked=changed;}
            if(dy>0) trackedAbove=changed;
        }
        for(int x=lo(dx);x<hi(dx);++x) for(int y=lo(dy);y<hi(dy);++y) for(int z=lo(dz);z<hi(dz);++z) {
            int const ix=x-dx*n,iy=y-dy*n,iz=z-dz*n;
            int8_t const original=source->layers>iy*(8/n) ? 127 : -127;
            int8_t const density=changed ? b->density[ix+n*(iz+n*iy)] : original;
            halo[index(x,y,z)]=modulation ?
                modulation->fromSnapshot(base[0]+x,base[1]+y,base[2]+z,original,density) : density;
        }
    }
    auto sample=[&](Cell p){return int(halo[index(p[0]-base[0],p[1]-base[1],p[2]-base[2])]);};
    auto const thickness=style.offset();
    // Noisy flat-shaded faces and nonzero normal offsets can fold along a
    // longer diagonal. Keep those meshes at full resolution.
    if(lod && !hasTrack && (!modulation || (style.smooth && !thickness)) &&
       detail::flatSheet(block,n,lod,thickness,halo,modulation ? &style : nullptr,sample,emit)) {
        if(reduced) *reduced=true;
        return true;
    }
    build(block,n,style.rounded,style.smooth,sample,[&](Quad face){
        for(auto& vertex:face) for(int i=0;i<3;++i)
            vertex.position[i]+=vertex.normal[i]*thickness;
        emit(face);
    },lowerFull && tracked,full && trackedAbove);
    return true;
}
}
