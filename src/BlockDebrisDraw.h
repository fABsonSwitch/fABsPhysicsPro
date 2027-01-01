#pragma once
#include "BlockDebrisRules.h"
namespace physics_pro::debris::draw {
struct UV {double u{},v{};};
struct Tile {
    UV lo{},hi{};
    unsigned flip{};
    // Optional per-face tint from a resource pack, R in the low byte.
    uint32_t rgba{};
    Vec color(Vec inherited) const {
        if(!rgba)return inherited;
        return {double(rgba&255)/255.,double((rgba>>8)&255)/255.,double((rgba>>16)&255)/255.};
    }
    bool valid() const {
        return lo.u>=0 && hi.u<=1 && lo.u<hi.u && lo.v>=0 && hi.v<=1 && lo.v<hi.v;
    }
};
struct Skin {
    std::array<Tile,6> tiles{};
    Bounds region{};
    Vec tint{1,1,1};
    bool alpha=false;
    bool valid() const {
        return tint.valid() && region.valid() &&
               std::all_of(tiles.begin(),tiles.end(),[](Tile const& t){return t.valid();});
    }
};
inline unsigned textureFace(unsigned side,bool door,bool upper) {
    // In blocks.json the lower door is the up/down texture and the
    // upper panel is the side texture. Each half is its own block state.
    return door ? (upper?2u:0u) : side;
}
inline Vec tintColor(bool tinted,uint32_t color) {
    if(!tinted || !(color&0xffffffu))return {1,1,1};
    return {double((color>>16)&255)/255.,double((color>>8)&255)/255.,double(color&255)/255.};
}
inline double fragmentLight(double light) {
    // Four-bit particle lighting rounds low intensities to zero after
    // face shading. Keep a dark, visible texel even at the lower bound.
    // The darkest face receives 0.4 of this value. It must still round
    // to at least one step in the four-bit triangle light channel.
    return std::clamp(light,.09,1.);
}
struct Vertex {Vec position,normal,color;UV uv;double alpha=1.;};
struct Instance {
    Shape shape;
    uint64_t id{};
    Vec old,p,size;
    Rotation prior,q;
    double scale{},oldScale{},brightness{},u{},v{},uvSize{};
    size_t skin{};
    double alpha=1.,oldAlpha=1.;
    uint8_t sky=15,blockLight=0;
    bool simplified{};
    double opacity(double t) const {return oldAlpha+(alpha-oldAlpha)*t;}
};
inline Instance snapshot(Body const& b,size_t skin,double brightness,Instance const* previous=nullptr,
                         Visual const* visual=nullptr) {
    bool const continuous=previous && previous->id==b.id && previous->shape==b.shape &&
                          (previous->p-b.position).sq()<16.;
    double const scale=visual?visual->scale:b.scale(),alpha=visual?visual->alpha:1.;
    return {b.shape,b.id,continuous?previous->p:b.previous,b.position,b.size,
        continuous?previous->q:b.prior,b.rotation,scale,continuous?previous->scale:scale,
        brightness,b.u,b.v,b.uvSize,skin,alpha,continuous?previous->alpha:alpha,15,0,continuous && previous->simplified};
}
inline unsigned face(Vec n) {
    auto x=std::abs(n.x),y=std::abs(n.y),z=std::abs(n.z);
    if(y>=x && y>=z) return n.y>0?1:0;
    if(z>=x) return n.z>0?3:2;
    return n.x>0?5:4;
}
inline UV project(unsigned side,Vec p,Tile const& t,Instance const& b,Bounds const& bounds) {
    if(b.uvSize==1.) p=bounds.min+p.times(bounds.size());
    UV uv{};
    switch(side) {
    case 0:uv={p.x,1-p.z};break;
    case 1:uv={p.x,p.z};break;
    case 2:uv={1-p.x,1-p.y};break;
    case 3:uv={p.x,1-p.y};break;
    case 4:uv={p.z,1-p.y};break;
    default:uv={1-p.z,1-p.y};break;
    }
    switch(t.flip) {
    case 1:uv={1-uv.v,uv.u};break;
    case 2:uv={uv.v,1-uv.u};break;
    case 3:uv={1-uv.u,1-uv.v};break;
    case 4:uv.u=1-uv.u;break;
    default:break;
    }
    double u=std::clamp(b.u+b.uvSize*uv.u,0.,1.);
    double v=std::clamp(b.v+b.uvSize*uv.v,0.,1.);
    return {t.lo.u+(t.hi.u-t.lo.u)*u,t.lo.v+(t.hi.v-t.lo.v)*v};
}
inline bool append(std::vector<Vertex>& vertices,Instance const& b,Skin const& skin,Vec camera,
                   double t,size_t budget) {
    if(!b.shape || !skin.valid() || !camera.valid() || !(t>=0 && t<=1) ||
       !b.old.valid() || !b.p.valid() || !b.size.valid() || !std::isfinite(b.brightness) ||
       !(b.scale>=0 && b.scale<=2 && b.oldScale>=0 && b.oldScale<=2) ||
       !(b.alpha>=0 && b.alpha<=1 && b.oldAlpha>=0 && b.oldAlpha<=1) || vertices.size()>budget ||
       b.shape->faces.size()>(budget-vertices.size())/3) return false;
    double const opacity=b.opacity(t);
    if(opacity==0 || b.oldScale+(b.scale-b.oldScale)*t==0) return true;
    size_t const first=vertices.size();
    auto const center=b.shape->box.center();
    auto const orientation=b.prior.between(b.q,t);
    auto const extent=b.size*(b.oldScale+(b.scale-b.oldScale)*t);
    auto const position=(b.old-camera)+(b.p-b.old)*t;
    auto transform=[&](Vec p) {return position+orientation.apply((p-center).times(extent));};
    auto const light=std::clamp(b.brightness,0.,1.);
    for(auto const& tri:b.shape->faces) {
        auto const a=transform(tri.a),c=transform(tri.c),d=transform(tri.b);
        if(!a.valid() || !c.valid() || !d.valid()) {vertices.resize(first);return false;}
        Vec normal=(d-a).cross(c-a).unit();
        if(normal.sq()<.5) continue;
        unsigned const which=face((tri.b-tri.a).cross(tri.c-tri.a));
        auto const& tile=skin.tiles[which];
        auto const color=tile.color(skin.tint)*light;
        auto emit=[&](Vec v,Vec p){vertices.push_back({v,normal,color,project(which,p,tile,b,skin.region),opacity});};
        emit(a,tri.a);emit(d,tri.b);emit(c,tri.c);
    }
    return vertices.size()>first;
}
}
