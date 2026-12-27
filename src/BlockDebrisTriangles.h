#pragma once
#include "BlockDebrisSprites.h"

namespace physics_pro::debris::particles::triangles {
// One rectangular sprite carries a right triangle with corners A=(0,0),
// B=(1,0), C=(0,1). Each encoded axis holds an absolute texture coordinate
// and a signed cross-axis delta. Vertex D also reconstructs B+C-A, so UVs
// are continuous whichever diagonal the native renderer chooses.
constexpr int absolute=16383,delta=8192,slots=512;
inline std::optional<float> tag(double base,double cross,float start) {
    if(!(base>=0 && base<=1) || !std::isfinite(cross) || std::abs(cross)>.0311) return {};
    int const d=int(std::round(cross*delta))+slots/2;
    int const n=int(std::round(base*absolute))*slots+d;
    return start*(1.f+float(n)/8388608.f);
}
inline bool encode(draw::UV a,draw::UV b,draw::UV c,Sprite& sprite) {
    auto u0=tag(a.u,0,64),v0=tag(a.v,0,128),u1=tag(b.u,b.v-a.v,256),v1=tag(c.v,c.u-a.u,512);
    if(!u0 || !v0 || !u1 || !v1) return false;
    sprite.lo={*u0,*v0};sprite.hi={*u1,*v1};
    return true;
}
struct Corner {draw::UV uv;bool x,y;};
inline std::optional<Corner> decode(float u,float v) {
    bool const x=u>=256 && u<512,y=v>=512 && v<1024;
    if(!(x || (u>=64 && u<128)) || !(y || (v>=128 && v<256))) return {};
    auto const a=int((u/(x?256.f:64.f)-1.f)*8388608.f);
    auto const b=int((v/(y?512.f:128.f)-1.f)*8388608.f);
    if(a%slots==0 || b%slots==0 || (!x && a%slots!=slots/2) || (!y && b%slots!=slots/2)) return {};
    return Corner{{double(a/slots)/absolute+double(b%slots-slots/2)/delta,
                   double(b/slots)/absolute+double(a%slots-slots/2)/delta},x,y};
}

inline bool append(std::vector<Sprite>& out,draw::Instance const& b,draw::Skin const& skin,
                   double t,bool nether,size_t budget) {
    if(!b.shape || !skin.valid() || !(t>=0 && t<=1) || !b.size.valid() || !b.p.valid() ||
       !b.old.valid() || !b.shape->box.valid() || !(b.size.x>0 && b.size.y>0 && b.size.z>0) ||
       !(b.scale>=0 && b.scale<=2 && b.oldScale>=0 && b.oldScale<=2) ||
       !(b.alpha>=0 && b.alpha<=1 && b.oldAlpha>=0 && b.oldAlpha<=1) ||
       !std::isfinite(b.brightness) || b.shape->faces.empty() || out.size()>budget ||
       b.shape->faces.size()>(budget-out.size())/2) return false;
    auto const at=out.size();
    auto const origin=(b.p-b.old)*t+b.old;
    auto const mid=b.shape->box.center();
    auto world=[&](Vec p) {
        auto q=(p-mid).times(b.size);
        return b.prior.apply(q)*((1.-t)*b.oldScale)+b.q.apply(q)*(t*b.scale);
    };
    auto const albedo=skin.tint*std::clamp(b.brightness,0.,1.);
    for(auto const& tri:b.shape->faces) {
        unsigned const side=draw::face((tri.b-tri.a).cross(tri.c-tri.a));
        auto uv=[&](Vec p){return draw::project(side,p,skin.tiles[side],b,skin.region);};
        Vec p[]{tri.a,tri.b,tri.c};
        Vec v[]{world(p[0]),world(p[1]),world(p[2])};
        size_t edge=0;
        for(size_t i=1;i<3;++i)
            if((v[(i+1)%3]-v[i]).sq()>(v[(edge+1)%3]-v[edge]).sq()) edge=i;
        size_t const next=(edge+1)%3,peak=(edge+2)%3;
        Vec const line=v[next]-v[edge];
        if(!(line.sq()>1.e-18)) {out.resize(at);return false;}
        double const f=std::clamp((v[peak]-v[edge]).dot(line)/line.sq(),0.,1.);
        Vec const foot=v[edge]+line*f;
        auto const footUV=uv(p[edge]+(p[next]-p[edge])*f);
        // Top-left is the right angle. Reverse the two legs on the second
        // rectangle to keep the normal on the original front side.
        auto rightTriangle=[&](size_t x,size_t y) {
            Vec const across=v[x]-foot,down=v[y]-foot;
            if(across.sq()<=1.e-18 || down.sq()<=1.e-18) return true;
            Vec const r=across.unit(),up=down.unit()*(-1.),normal=r.cross(up).unit();
            Sprite row{origin+(v[x]+v[y])*.5,r,up,normal,albedo*directional(normal,nether),
                std::sqrt(across.sq())*.5,std::sqrt(down.sq())*.5,b.opacity(t),{},{}};
            if(!valid(row) || !encode(footUV,uv(p[x]),uv(p[y]),row)) return false;
            out.push_back(row);
            return true;
        };
        if(!rightTriangle(edge,peak) || !rightTriangle(peak,next)) {out.resize(at);return false;}
    }
    return out.size()>at;
}

// Use only after explicit detection of an exported shader pack. An untagged
// cube can share the same batch. Reserve six slots for each remaining body
// to avoid dropping the tail of a normal 512-body frame.
inline Build prepareTagged(std::span<draw::Instance const> items,std::span<draw::Skin const> skins,
                           double t,bool nether=false,size_t budget=faceCap) {
    Build build;
    budget=std::min(budget,faceCap);
    if(!(t>=0 && t<=1)) return build;
    size_t reserve=0;
    for(auto const& b:items) {
        if(!b.shape) continue;
        reserve+=b.shape==mesh::cube()?6:std::max(size_t(6),std::min(budget,b.shape->faces.size())*2);
        if(reserve>=budget) break;
    }
    build.faces.reserve(std::min(budget,reserve));
    for(size_t i=0;i<items.size();++i) {
        auto const& item=items[i];
        size_t const free=budget-build.faces.size();
        auto const leave=std::min(free/6,items.size()-1-i)*6;
        if(item.skin<skins.size() && item.shape!=mesh::cube() && append(build.faces,item,
           skins[item.skin],t,nether,budget-leave)) {++build.bodies;continue;}
        appendRegular(build,{&item,1},skins,t,false,budget,nether);
    }
    return build;
}
}
