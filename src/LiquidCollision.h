#pragma once
#include "LiquidSources.h"
#include <span>

namespace physics_pro::liquid {
struct V {
    float x{},y{},z{};
    float& operator[](int axis){return axis==0?x:axis==1?y:z;}
    float operator[](int axis) const {return axis==0?x:axis==1?y:z;}
    V operator+(V b) const {return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b) const {return {x-b.x,y-b.y,z-b.z};}
    V operator*(float s) const {return {s*x,s*y,s*z};}
    float dot(V b) const {return x*b.x+y*b.y+z*b.z;}
    V cross(V b) const {return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    float square() const {return dot(*this);}
    V limited(float cap) const {float const s=square();return s>cap*cap ? *this*(cap/std::sqrt(s)) : *this;}
};
inline BlockKey cell(V p) {return {int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};}
inline BlockKey plus(BlockKey a,BlockKey b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline constexpr BlockKey offsets[]{{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};
// Partial cells carry their real collision boxes, see Read::boxes.
enum class Voxel { Empty,Solid,Missing,Magma,Water,Partial };
struct Box {V lo,hi;};
// Boxes in cell coordinates. Fences reach half a block above their cell.
inline Voxel shapeVoxel(std::span<Box const> shape) {
    if(shape.empty()) return Voxel::Empty;
    for(auto const& b:shape) {
        bool full=true;
        for(int i=0;i<3;++i) full=full && std::abs(b.lo[i])<1.e-5f && std::abs(b.hi[i]-1.f)<1.e-5f;
        if(full) return Voxel::Solid;
    }
    return Voxel::Partial;
}
struct Contact {BlockKey key;Voxel type;};
namespace collision {
inline V nearest(V p,Box b) {
    for(int i=0;i<3;++i) p[i]=std::clamp(p[i],b.lo[i],b.hi[i]);
    return p;
}
inline V face(V p,Box b) {
    V normal{};
    float best=1.e20f;
    for(int i=0;i<3;++i) {
        float a=p[i]-b.lo[i],c=b.hi[i]-p[i];
        if(a<best) {best=a;normal={};normal[i]=-1;}
        if(c<best) {best=c;normal={};normal[i]=1;}
    }
    return normal;
}
inline bool sweep(V start,V end,Box b,float r,float& entry,V& normal) {
    float exit=1;entry=0;normal={};
    for(int i=0;i<3;++i) {
        float delta=end[i]-start[i];
        float a=b.lo[i]-r-start[i],c=b.hi[i]+r-start[i];
        if(std::abs(delta)<1.e-8f) {
            if(a>0 || c<0) return false;
            continue;
        }
        float const inverse=1.f/delta;
        a*=inverse;c*=inverse;
        if(a>c) std::swap(a,c);
        if(a>entry) {entry=a;normal={};normal[i]=delta>0?-1.f:1.f;}
        exit=std::min(exit,c);
        if(exit<entry) return false;
    }
    return true;
}
inline V correctLocal(V p,V guide,Box b,float r) {
    auto nearPoint=nearest(p,b),diff=p-nearPoint;
    float const d=diff.square();
    if(d>=r*r) {
        V normal;float t;
        if(!sweep(guide,p,b,r,t,normal) || normal.square()==0.f) return p;
        auto hit=guide+(p-guide)*std::max(0.f,t-.0001f);
        auto rest=p-hit;
        rest=rest-normal*std::min(0.f,rest.dot(normal));
        return hit+rest+normal*.0001f;
    }
    if(d>1.e-12f) return nearPoint+diff*(r*(1.f/std::sqrt(d)));
    for(int i=0;i<3;++i) {
        if(guide[i]<=b.lo[i]-r) {p[i]=b.lo[i]-r;return p;}
        if(guide[i]>=b.hi[i]+r) {p[i]=b.hi[i]+r;return p;}
    }
    auto normal=face(p,b);
    for(int i=0;i<3;++i) {
        if(normal[i]<0) p[i]=b.lo[i]-r;
        if(normal[i]>0) p[i]=b.hi[i]+r;
    }
    return p;
}
// The reference resolves every contact relative to the middle of its box. The
// rounding this leaves on a face decides which cells the next query visits.
inline V correct(V p,V guide,Box b,float r) {
    V const middle=(b.lo+b.hi)*.5f,half=(b.hi-b.lo)*.5f;
    return middle+correctLocal(p-middle,guide-middle,{half*-1.f,half},r);
}
inline bool touch(V p,Box b,float band,V& n) {
    n=p-nearest(p,b);
    float const sq=n.square();
    if(sq>band*band) return false;
    n=sq>1.e-12f ? n*(1.f/std::sqrt(sq)) : face(p,b);
    return true;
}
struct Normals {
    V data[8]{};
    int count{};
    void add(V p,Box b,float band) {
        V n;
        if(count>=8 || !touch(p,b,band,n)) return;
        for(int i=0;i<count;++i) if(data[i].dot(n)>.999f) return;
        data[count++]=n;
    }
};
// Slabs, stairs, fences and similar shapes. The reference keeps them out of
// the voxel grid: single boxes, not merged with solid neighbors, and resolved
// before the voxels. Sources without boxes compile to nothing.
template<class Read,class Visit>
void partials(V p,V guide,float reach,BlockKey origin,Read& read,Visit&& visit) {
    if constexpr(requires {read.boxes(origin);}) {
        int low[3],high[3];
        for(int i=0;i<3;++i) {
            low[i]=int(std::floor(std::min(guide[i],p[i])-reach));
            high[i]=int(std::floor(std::max(guide[i],p[i])+reach));
        }
        --low[1];
        for(int z=low[2];z<=high[2];++z) for(int y=low[1];y<=high[1];++y) for(int x=low[0];x<=high[0];++x) {
            BlockKey const key=plus({x,y,z},origin);
            if(read(key)!=Voxel::Partial) continue;
            V const at{float(x),float(y),float(z)};
            for(Box const& b:read.boxes(key)) visit(Box{b.lo+at,b.hi+at});
        }
    }
}
template<class Read>
void resolvePartials(V& p,V guide,float r,BlockKey origin,Read& read) {
    partials(p,guide,r,origin,read,[&](Box b){p=correct(p,guide,b,r);});
}
enum class Stage { Integrate,Apply,Final };
template<Stage stage,class Read>
bool process(V& p,V guide,float r,BlockKey origin,Read& read,Contact* sink=nullptr,
             Normals* normals=nullptr,float distance=0) {
    constexpr bool integrate=stage==Stage::Integrate,finish=stage==Stage::Final;
    auto const reach=finish?distance:r;
    int low[3],high[3];
    for(int i=0;i<3;++i) {
        low[i]=int(std::floor((finish?p[i]:std::min(guide[i],p[i]))-reach));
        high[i]=std::min(low[i]+(finish?1:2),int(std::floor((finish?p[i]:std::max(guide[i],p[i]))+reach)));
    }
    for(int z=low[2];z<=high[2];++z) for(int y=low[1];y<=high[1];++y) for(int x=low[0];x<=high[0];++x) {
        BlockKey const key=plus({x,y,z},origin);
        auto const type=read(key);
        if(type==Voxel::Empty || type==Voxel::Partial) continue;
        Box box{{float(x),float(y),float(z)},{float(x+1),float(y+1),float(z+1)}};
        if(type!=Voxel::Solid) {
            if constexpr(stage!=Stage::Apply) {
                V normal;float t;
                if((p-nearest(p,box)).square()<r*r || (integrate && sweep(guide,p,box,r,t,normal))) {
                    if(sink) *sink={key,type};
                    return false;
                }
            }
            continue;
        }
        if constexpr(stage!=Stage::Apply) {
            if constexpr(requires {read.solidMask(key);}) {
                auto const mask=read.solidMask(key);
                for(int axis=0;axis<3;++axis) {
                    box.lo[axis]-=float((mask>>(2*axis))&1u);
                    box.hi[axis]+=float((mask>>(2*axis+1))&1u);
                }
            } else for(int axis=0;axis<3;++axis) {
                if(read(plus(key,offsets[2*axis]))==Voxel::Solid) box.lo[axis]-=1;
                if(read(plus(key,offsets[2*axis+1]))==Voxel::Solid) box.hi[axis]+=1;
            }
        }
        if constexpr(finish) {if(normals) normals->add(p,box,distance);}
        else p=correct(p,guide,box,r);
    }
    return true;
}
}
}
