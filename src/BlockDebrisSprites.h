#pragma once
#include "BlockDebrisDraw.h"
#include <span>

namespace physics_pro::debris::particles {
// Both v190b solid and transparent shaders use Java 26.4's two normalized
// diffuse directions and a separate lightmap. Do not modulate opacity.
inline double directional(Vec normal,bool nether=false) {
    static const auto first=Vec{.2,1.,-.7}.unit();
    static const auto second=Vec{-.2,1.,.7}.unit();
    auto const fill=nether?first*(-1.):second;
    return std::min(1.,.4+.6*(std::max(0.,normal.dot(first))+std::max(0.,normal.dot(fill))));
}
struct Sprite {
    Vec center,right,up,normal,color;
    double halfWidth,halfHeight,alpha;
    draw::UV lo,hi;
    std::array<uint8_t,4> marker{};
    uint8_t sky=15,blockLight=0;
};
inline bool valid(Sprite const& p) {
    return p.center.valid() && p.color.valid() && p.normal.valid() && p.right.valid() && p.up.valid() &&
           std::abs(p.normal.sq()-1.)<.001 && std::abs(p.right.sq()-1.)<.001 &&
           std::abs(p.up.sq()-1.)<.001 && std::abs(p.right.dot(p.up))<.001 &&
           p.halfWidth>0 && p.halfWidth<16 && p.halfHeight>0 && p.halfHeight<16 &&
           p.alpha>0 && p.alpha<=1 && p.lo.u>=0 && p.lo.u<=1 && p.lo.v>=0 && p.lo.v<=1 &&
           p.hi.u>=0 && p.hi.u<=1 && p.hi.v>=0 && p.hi.v<=1;
}
struct Build {
    std::vector<Sprite> faces;
    unsigned bodies{},skipped{},approximated{};
};
constexpr size_t faceCap=4096;
inline void appendRegular(Build& result,std::span<draw::Instance const> items,std::span<draw::Skin const> skins,
                          double t,bool strips,size_t budget,bool nether) {
    if(!(t>=0 && t<=1)) return;
    auto& faces=result.faces;
    budget=std::min(faceCap,budget);
    if(faces.size()>budget) return;
    faces.reserve(std::min(items.size(),budget/6)*6);
    for(size_t index=0;index<items.size();++index) {
        auto const& b=items[index];
        if(!b.shape || b.skin>=skins.size() || !skins[b.skin].valid() || !b.shape->box.valid() ||
           !b.p.valid() || !b.old.valid() || !b.size.valid() || !std::isfinite(b.brightness) ||
           !(b.oldScale>=0 && b.oldScale<=2 && b.scale>=0 && b.scale<=2) ||
           !(b.oldAlpha>=0 && b.oldAlpha<=1 && b.alpha>=0 && b.alpha<=1) ||
           !(b.size.x>0 && b.size.y>0 && b.size.z>0)) {++result.skipped;continue;}
        double const alpha=b.opacity(t);
        if(alpha==0) continue;
        auto const& skin=skins[b.skin];
        auto const box=b.shape->box;
        auto const center=box.center();
        auto const origin=b.old+(b.p-b.old)*t;
        auto const orientation=b.prior.between(b.q,t);
        auto const scale=b.oldScale+(b.scale-b.oldScale)*t;
        auto local=[&](Vec v){
            auto const q=v.times(b.size);
            return orientation.apply(q)*scale;
        };
        auto initial=faces.size();
        auto const light=std::clamp(b.brightness,0.,1.);
        // x and y are the two model-space half extents after local().
        auto add=[&](Vec mid,Vec horizontal,Vec vertical,unsigned side,Vec x,Vec y) {
            auto const& tile=skin.tiles[side];
            auto const color=tile.color(skin.tint)*light;
            if(tile.flip==1 || tile.flip==2) {
                auto h=horizontal;
                horizontal=vertical;vertical=h*(-1.);
                h=x;
                x=y;y=h*(-1.);
            }
            auto const right=x.unit(),normal=x.cross(y).unit(),up=normal.cross(right);
            Sprite s{origin+local(mid-center),right,up,normal,color*directional(normal,nether),
                std::sqrt(x.sq()),y.dot(up),alpha,
                draw::project(side,mid-horizontal+vertical,tile,b,skin.region),
                draw::project(side,mid+horizontal-vertical,tile,b,skin.region)};
            s.sky=b.sky;s.blockLight=b.blockLight;
            if(!valid(s)) return false;
            faces.push_back(s);
            return true;
        };
        bool ok=true;
        // A general triangle cannot be represented by one particle rectangle.
        // Two half-height strips conserve its area and preserve its plane.
        bool const triangular=strips && b.shape!=mesh::cube() &&
            b.shape->faces.size()<=((budget-initial)/2);
        if(triangular) {
            for(auto const& tri:b.shape->faces) {
                auto a=tri.a,c=tri.c,d=tri.b;
                if((c-d).sq()>(a-d).sq() && (c-d).sq()>(c-a).sq()) {auto tmp=a;a=d;d=c;c=tmp;}
                else if((c-a).sq()>(a-d).sq()) {auto tmp=d;d=a;a=c;c=tmp;}
                auto const base=d-a,mid=(a+d)*.5,along=base.unit();
                auto const height=c-mid-along*(c-mid).dot(along);
                auto const side=draw::face(base.cross(height));
                for(double f:{.25,.75}) {
                    auto const across=base*((1.-f)*.5),down=height*.25;
                    if(!add(mid+(c-mid)*f,across,down,side,local(across),local(down))) {ok=false;break;}
                }
                if(!ok) break;
            }
        } else if(budget-initial>=6) {
            auto const h=box.size()*.5;
            Vec const x{h.x,0,0},y{0,h.y,0},z{0,0,h.z};
            // Six faces share three half axes. Rotate each once.
            auto const rx=local(x),ry=local(y),rz=local(z);
            ok=add(center-y,x,z,0,rx,rz) && add(center+y,x,z*(-1.),1,rx,rz*(-1.)) &&
               add(center-z,x*(-1.),y,2,rx*(-1.),ry) && add(center+z,x,y,3,rx,ry) &&
               add(center-x,z,y,4,rz,ry) && add(center+x,z*(-1.),y,5,rz*(-1.),ry);
        } else ok=false;
        if(!ok || faces.size()==initial) {
            faces.resize(initial);++result.skipped;continue;
        }
        if(b.shape!=mesh::cube()) ++result.approximated;
        ++result.bodies;
    }
}
inline Build prepare(std::span<draw::Instance const> items,std::span<draw::Skin const> skins,
                     double t,bool strips=false,size_t budget=faceCap,bool nether=false) {
    Build result;
    appendRegular(result,items,skins,t,strips,budget,nether);
    return result;
}
}
