#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace physics_pro::tessellation {

struct Settings { bool enabled=false; int distance=64; };
struct Point {float x{},y{},z{};};
struct Corner {Point base; float weight{};};
using Quad=std::array<Corner,4>; // SE, NE, NW, SW in OceanMesh. Use the unmoved corners.
struct UV {float u{},v{};};
struct Vertex {Point base,position; float weight{};};
struct Levels {
    // Outer order is u=0, v=0, u=1, v=1. Opposite maxima set the two inner levels.
    std::array<int,4> outer{1,1,1,1};
    int vertical() const {return std::max(outer[0],outer[2]);}
    int horizontal() const {return std::max(outer[1],outer[3]);}
};

inline bool finite(Point p) {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
inline float length(Point p) {return std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z);}

inline int edgeLevel(Point a,Point b,Point modelOffset,Settings settings) {
    if(!settings.enabled || !finite(a) || !finite(b) || !finite(modelOffset)) return 1;
    float const distance=length({(a.x+b.x)*.5f+modelOffset.x,(a.y+b.y)*.5f+modelOffset.y,
                                 (a.z+b.z)*.5f+modelOffset.z});
    float const farLimit=float(std::clamp(settings.distance,16,512));
    if(!(distance<farLimit)) return 1;
    float const nearLimit=std::min(32.f,farLimit*.5f);
    float const t=std::clamp((distance-nearLimit)/(farLimit-nearLimit),0.f,1.f);
    float const fade=t*t*(3.f-2.f*t);
    float const nearCount=std::clamp(length({b.x-a.x,b.y-a.y,b.z-a.z})/.25f,1.f,8.f);
    return int(std::floor(nearCount*(1.f-fade)+fade+.5f));
}

inline Levels plan(Quad const& q,Point modelOffset,Settings settings={}) {
    auto edge=[&](int a,int b){return edgeLevel(q[a].base,q[b].base,modelOffset,settings);};
    return {{edge(3,2),edge(3,0),edge(0,1),edge(2,1)}};
}

inline std::array<float,4> weights(UV p) {
    return {p.u*(1-p.v),p.u*p.v,(1-p.u)*p.v,(1-p.u)*(1-p.v)};
}
inline float interpolate(std::array<float,4> values,std::array<float,4> w) {
    return values[0]*w[0]+values[1]*w[1]+values[2]*w[2]+values[3]*w[3];
}
inline Point pointAt(std::array<Point,4> const& p,std::array<float,4> w) {
    return {interpolate({p[0].x,p[1].x,p[2].x,p[3].x},w),
            interpolate({p[0].y,p[1].y,p[2].y,p[3].y},w),
            interpolate({p[0].z,p[1].z,p[2].z,p[3].z},w)};
}

// The callback takes interpolated base position and signed wave weight. It
// returns a displacement vector in blocks, using the same snapshot for all quads.
template<class Displace>
std::optional<Vertex> evaluate(Quad const& q,UV coord,Displace&& displace) {
    if(!(coord.u>=0 && coord.u<=1 && coord.v>=0 && coord.v<=1)) return {};
    auto const w=weights(coord);
    auto const base=pointAt({q[0].base,q[1].base,q[2].base,q[3].base},w);
    float const factor=interpolate({q[0].weight,q[1].weight,q[2].weight,q[3].weight},w);
    if(!finite(base) || !std::isfinite(factor)) return {};
    auto const delta=displace(base,factor);
    Point const finalPoint{base.x+delta.x,base.y+delta.y,base.z+delta.z};
    if(!finite(finalPoint)) return {};
    return Vertex{base,finalPoint,factor};
}

// If the original shader produced displaced corners and clip-space effects,
// correct only the position difference. MVP is column-major. Delta has w=0.
using Clip=std::array<float,4>;
inline std::optional<Clip> correctedClip(UV uv,Point displaced,std::array<Point,4> const& coarse,
                                         std::array<Clip,4> const& clip,std::array<float,16> const& mvp) {
    if(!(uv.u>=0 && uv.u<=1 && uv.v>=0 && uv.v<=1)) return {};
    auto const w=weights(uv);
    Point const p=pointAt(coarse,w);
    Clip out{};
    for(int i=0;i<4;++i) {
        out[i]=interpolate({clip[0][i],clip[1][i],clip[2][i],clip[3][i]},w)
              +mvp[i]*(displaced.x-p.x)+mvp[4+i]*(displaced.y-p.y)+mvp[8+i]*(displaced.z-p.z);
        if(!std::isfinite(out[i])) return {};
    }
    return out;
}

// Portable equal-spacing quad topology. A fixed-order triangulation joins
// each independently divided outer edge to its side of the inner rectangle.
// A native tessellator may choose other diagonals between the same vertices.
struct Topology {
    using Index=std::uint8_t;
    std::array<UV,81> uv{};
    std::array<Index,384> indices{};
    int vertexCount{},indexCount{};

    bool build(Levels levels) {
        vertexCount=indexCount=0;
        for(int level:levels.outer) if(level<1 || level>8) return false;
        auto add=[&](float u,float v) {
            uv[vertexCount]={u,v};
            return Index(vertexCount++);
        };
        auto face=[&](Index a,Index b,Index c) {
            indices[indexCount++]=a; indices[indexCount++]=b; indices[indexCount++]=c;
        };
        if(levels.horizontal()==1 && levels.vertical()==1) {
            add(1,0);add(1,1);add(0,1);add(0,0);
            face(0,1,2);face(2,3,0);
            return true;
        }
        int const h=std::max(2,levels.horizontal()),v=std::max(2,levels.vertical());
        auto inside=[&](int x,int y) {return Index((y-1)*(h-1)+x-1);};
        for(int y=1;y<v;++y) for(int x=1;x<h;++x) {
            add(float(x)/h,float(y)/v);
            if(x>1 && y>1) {
                face(inside(x,y-1),inside(x,y),inside(x-1,y));
                face(inside(x-1,y),inside(x-1,y-1),inside(x,y-1));
            }
        }

        // Walk bottom, right, top and left counterclockwise. Construct
        // reversed fractions directly to match adjoining patch coordinates.
        std::array<Index,4> corner{add(0,0),add(1,0),add(1,1),add(0,1)};
        for(int side=0;side<4;++side) {
            int const count=levels.outer[(side+1)%4];
            int const span=(side%2)?v:h;
            std::array<Index,9> outer{};
            outer[0]=corner[side];
            outer[count]=corner[(side+1)%4];
            for(int i=1;i<count;++i) {
                float const pos=float(i)/count,rev=float(count-i)/count;
                if(side==0) outer[i]=add(pos,0);
                if(side==1) outer[i]=add(1,pos);
                if(side==2) outer[i]=add(rev,1);
                if(side==3) outer[i]=add(0,rev);
            }
            auto inner=[&](int i) {
                if(side==0) return inside(i,1);
                if(side==1) return inside(h-1,i);
                if(side==2) return inside(h-i,v-1);
                return inside(1,v-i);
            };
            int a=0,b=1;
            while(a<count || b<span-1) {
                if(a<count && (b==span-1 || (a+1)*span <= (b+1)*count)) {
                    face(outer[a],outer[a+1],inner(b));
                    ++a;
                } else {
                    face(outer[a],inner(b+1),inner(b));
                    ++b;
                }
            }
        }
        return true;
    }
};
} // namespace physics_pro::tessellation
