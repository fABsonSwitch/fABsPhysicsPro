#pragma once
#include "BlockDebrisSprites.h"

namespace physics_pro::debris::particles::triangles {
// One rectangular sprite carries a right triangle with corners A=(0,0),
// B=(1,0), C=(0,1). Each encoded axis holds an absolute texture coordinate
// and a signed cross-axis delta. Vertex D also reconstructs B+C-A, so UVs
// are continuous whichever diagonal the native renderer chooses.
// The native particle stream preserves normalized 1/2048 increments and
// byte colors. Each UV component carries a 10-bit atlas cell plus one
// corner bit. Red and the high nibble of green identify this protocol.
using Marker=std::array<uint8_t,4>;
// Decoder samples cell centers, including when the block UV is exactly on a
// tile boundary. A normalized upper endpoint rounded down at an aligned seam
// lands in the NEXT tile. Select cells inside the actual per-face rectangle,
// allowing one nominal 16x16 texel for filtering on each edge.
struct Cells {
    int first,last;
    Cells(double lo,double hi) {
        double const pad=std::min(1.,(hi-lo)*64.);
        first=int(std::ceil(lo*1024.-.5+pad));
        last=int(std::floor(hi*1024.-.5-pad));
    }
    int at(double v) const {return std::clamp(int(std::floor(v*1024.)),first,last);}
};
inline bool encode(draw::UV a,draw::UV b,draw::UV c,Sprite& sprite,
                   draw::Tile const& tile={{0,0},{1,1},0}) {
    for(auto p:{a,b,c})
        if(!(p.u>=0 && p.u<=1 && p.v>=0 && p.v<=1)) return false;
    if(!(sprite.color.x>=0 && sprite.color.x<=1 && sprite.alpha>=0 && sprite.alpha<=1) ||
       sprite.color.x!=sprite.color.y || sprite.color.x!=sprite.color.z) return false;
    if(!tile.valid()) return false;
    Cells const u(tile.lo.u,tile.hi.u),v(tile.lo.v,tile.hi.v);
    if(u.first>u.last || v.first>v.last) return false;
    int const au=u.at(a.u),av=v.at(a.v);
    int const du=u.at(c.u)-au,dv=v.at(b.v)-av;
    if(std::abs(du)>31 || std::abs(dv)>31) return false;
    unsigned const packed=unsigned(du+31)*64+unsigned(dv+31);
    unsigned const light=unsigned(std::round(sprite.color.x*15.));
    unsigned const alpha=unsigned(std::round(sprite.alpha*7.));
    sprite.marker={247,uint8_t(32+(packed>>8)),uint8_t(packed&255),uint8_t(128+alpha*16+light)};
    sprite.lo={au/2048.,av/2048.};
    sprite.hi={(1024+u.at(b.u))/2048.,(1024+v.at(c.v))/2048.};
    return true;
}
struct Corner {draw::UV uv;bool x,y;double light,alpha;};
inline std::optional<Corner> decode(float u,float v,Marker code={}) {
    if(code[0]!=247 || code[1]<32 || code[1]>=48 || code[3]<128 ||
       !(u>=0 && u<1 && v>=0 && v<1)) return {};
    int const packed=256*(code[1]-32)+code[2],du=packed/64-31,dv=packed%64-31;
    if(du>31 || dv>31) return {};
    int const a=int(std::round(u*2048.f)),b=int(std::round(v*2048.f));
    if(a>=2048 || b>=2048 || std::abs(u*2048-a)>.16 || std::abs(v*2048-b)>.16) return {};
    bool const x=a>=1024,y=b>=1024;
    return Corner{{((a%1024)+.5+(y?du:0))/1024.,((b%1024)+.5+(x?dv:0))/1024.},
                   x,y,(code[3]%16)/15.,(code[3]/16-8)/7.};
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
    auto const orientation=b.prior.between(b.q,t);
    auto const scale=b.oldScale+(b.scale-b.oldScale)*t;
    auto world=[&](Vec p) {
        auto q=(p-mid).times(b.size);
        return orientation.apply(q)*scale;
    };
    auto const light=std::clamp(b.brightness,0.,1.);
    for(auto const& tri:b.shape->faces) {
        unsigned const side=draw::face((tri.b-tri.a).cross(tri.c-tri.a));
        auto const albedo=skin.tiles[side].color(skin.tint)*light;
        auto uv=[&](Vec p){return draw::project(side,p,skin.tiles[side],b,skin.region);};
        Vec p[]{tri.a,tri.b,tri.c};
        // Pick the split in model space. In a rotating equilateral or
        // isosceles face rounding noise must not change the UV mapping.
        Vec local[]{p[0].times(b.size),p[1].times(b.size),p[2].times(b.size)};
        Vec v[]{world(p[0]),world(p[1]),world(p[2])};
        size_t edge=0;
        for(size_t i=1;i<3;++i)
            if((local[(i+1)%3]-local[i]).sq()>(local[(edge+1)%3]-local[edge]).sq()) edge=i;
        size_t const next=(edge+1)%3,peak=(edge+2)%3;
        Vec const line=v[next]-v[edge];
        if(!(line.sq()>1.e-18)) {out.resize(at);return false;}
        Vec const base=local[next]-local[edge];
        double const f=std::clamp((local[peak]-local[edge]).dot(base)/base.sq(),0.,1.);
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
            row.sky=b.sky;
            row.blockLight=b.blockLight;
            if(!valid(row) || !encode(footUV,uv(p[x]),uv(p[y]),row,skin.tiles[side])) return false;
            out.push_back(row);
            return true;
        };
        if(!rightTriangle(edge,peak) || !rightTriangle(peak,next)) {out.resize(at);return false;}
    }
    return out.size()>at;
}

// Allocate detail at publication, once per tick. Always retain room for
// six box faces per visible body. A shard demoted under pressure keeps its
// silhouette until it expires even if earlier neighbours disappear.
inline void allocateDetail(std::span<draw::Instance> items,size_t budget=faceCap) {
    size_t extra=budget-std::min(budget,items.size()*6);
    for(auto& item:items) {
        if(item.simplified || !item.shape || item.shape==mesh::cube()) continue;
        size_t const full=item.shape->faces.size()*2;
        size_t const cost=full-std::min<size_t>(full,6);
        if(cost>extra) item.simplified=true;
        else extra-=cost;
    }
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
        reserve+=b.simplified || b.shape==mesh::cube()?6:std::max(size_t(6),std::min(budget,b.shape->faces.size())*2);
        if(reserve>=budget) break;
    }
    build.faces.reserve(std::min(budget,reserve));
    for(size_t i=0;i<items.size();++i) {
        auto const& item=items[i];
        size_t const free=budget-build.faces.size();
        auto const leave=std::min(free/6,items.size()-1-i)*6;
        if(!item.simplified && item.skin<skins.size() && item.shape!=mesh::cube() && append(build.faces,item,
           skins[item.skin],t,nether,budget-leave)) {++build.bodies;continue;}
        appendRegular(build,{&item,1},skins,t,false,budget,nether);
    }
    return build;
}
}
