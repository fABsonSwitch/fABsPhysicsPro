#pragma once
#include "BlockDebrisTriangles.h"

namespace physics_pro::debris::particles::mob {
using UV=draw::UV;
inline UV mix(UV a,UV b,double t=.5) {
    return {a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t};
}
// Split the right-angle sprite in its own tangent plane. Restrict clipping
// to packs with the v2 decoder. The ordinary particle path uses thin strips.
struct Corner {Vec p;UV uv;};
inline Corner mid(Corner a,Corner b) {return {(a.p+b.p)*.5,mix(a.uv,b.uv)};}
inline bool emit(std::vector<Sprite>& out,Corner a,Corner b,Corner c,Vec tint,double opacity,
                 bool tagged,unsigned depth,size_t budget) {
    auto const x=b.p-a.p,y=a.p-c.p;
    if(x.sq()<1.e-16 || y.sq()<1.e-16) return true;
    auto const right=x.unit(),up=y.unit(),normal=right.cross(up).unit();
    double const w=std::sqrt(x.sq())*.5,h=std::sqrt(y.sq())*.5;
    Sprite sprite{(b.p+c.p)*.5,right,up,normal,tint,w,h,opacity,{},{}};
    if(!valid(sprite) || out.size()>=budget) return false;
    if(tagged && triangles::encode(a.uv,b.uv,c.uv,sprite)) {
        out.push_back(sprite);
        return true;
    }
    if(tagged && depth && tint.x==tint.y && tint.x==tint.z) {
        auto const ab=mid(a,b),bc=mid(b,c),ca=mid(c,a);
        return emit(out,a,ab,ca,tint,opacity,true,depth-1,budget) &&
               emit(out,ab,b,bc,tint,opacity,true,depth-1,budget) &&
               emit(out,ca,bc,c,tint,opacity,true,depth-1,budget) &&
               emit(out,bc,ca,ab,tint,opacity,true,depth-1,budget);
    }
    // Cover the full sloping edge. Midpoint-width strips leave holes
    // between neighboring triangles when viewed against the sky.
    unsigned const strips=std::clamp(unsigned(std::ceil(std::min(w,h)*64.)),3u,6u);
    if(out.size()+strips>budget) return false;
    for(unsigned i=0;i<strips;++i) {
        double const t=(i+.5)/strips;
        double const width=1.-double(i)/strips;
        sprite.center=a.p+x*(width*.5)-y*t;
        sprite.halfWidth=w*width;
        sprite.halfHeight=h/strips;
        sprite.lo=mix(a.uv,c.uv,double(i)/strips);
        auto const end=mix(b.uv,c.uv,t);
        sprite.hi={end.u,std::clamp(end.v+(c.uv.v-a.uv.v)*.5/strips,0.,1.)};
        if(!valid(sprite)) return false;
        out.push_back(sprite);
    }
    return true;
}
inline bool append(Build& result,std::span<draw::Vertex const> vertices,bool tagged,size_t budget=faceCap) {
    if(vertices.empty() || vertices.size()%3) return false;
    auto& out=result.faces;
    auto const before=out.size();
    budget=std::min(budget,faceCap);
    for(size_t i=0;i<vertices.size();i+=3) {
        auto const v=vertices.subspan(i,3);
        unsigned longest=0;
        for(unsigned j=1;j<3;++j)
            if((v[(j+1)%3].position-v[j].position).sq()>
               (v[(longest+1)%3].position-v[longest].position).sq()) longest=j;
        auto const& a=v[longest];auto const& b=v[(longest+1)%3];auto const& c=v[(longest+2)%3];
        auto const line=b.position-a.position;
        if(line.sq()<=1.e-16) continue;
        auto const t=std::clamp((c.position-a.position).dot(line)/line.sq(),0.,1.);
        Corner foot{a.position+line*t,mix(a.uv,b.uv,t)},peak{c.position,c.uv};
        if(!emit(out,foot,{a.position,a.uv},peak,a.color,a.alpha,tagged,2,budget) ||
           !emit(out,foot,peak,{b.position,b.uv},a.color,a.alpha,tagged,2,budget)) {
            out.resize(before);
            return false;
        }
    }
    return out.size()>before;
}

// One model may expand to more sprites than a single particle submission,
// especially on packs that need strips. Validate all batches before drawing.
inline bool batches(std::vector<Build>& output,std::span<draw::Vertex const> vertices,bool tagged) {
    if(vertices.empty() || vertices.size()%3 || vertices.size()>4096*3) return false;
    std::vector<Build> ready;
    // At depth two, each of two halves produces up to 16 leaves of six strips.
    constexpr size_t worst=2*16*6;
    while(!vertices.empty()) {
        if(ready.empty() || ready.back().faces.size()+worst>faceCap) {
            if(ready.size()==8) return false;
            ready.emplace_back().faces.reserve(std::min(faceCap,vertices.size()*2));
        }
        auto const room=faceCap-ready.back().faces.size();
        auto const count=std::min(vertices.size(),(room/worst)*3);
        if(!append(ready.back(),vertices.first(count),tagged)) return false;
        vertices=vertices.subspan(count);
    }
    output=std::move(ready);
    return true;
}
}
