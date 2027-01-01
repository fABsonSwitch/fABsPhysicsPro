#pragma once
#include "BlockDebrisDraw.h"
#include <charconv>
#include <string_view>
#include <cstddef>

namespace physics_pro::debris::pack {
// Tessera API 5/6. Preserve its Win64 C layout regardless of the compiler.
struct Face {
    uint8_t face, tint;
    uint32_t tintRgba;
    char texture[128];
};
static_assert(sizeof(Face)==136 && offsetof(Face,texture)==8);
struct Quad {
    float pos[12], uv[8], normal[3];
    uint32_t tintRgba;
    int8_t dir, cull, tint;
    uint8_t shade, cutout, translucent;
    char texture[128];
};
static_assert(sizeof(Quad)==232 && offsetof(Quad,texture)==102);

template<class Lookup>
bool apply(draw::Skin& skin,Face const& f,Lookup&& lookup) {
    // West, east, bottom, top, north, south -> Bedrock texture slots.
    constexpr unsigned slots[]={4,5,0,1,2,3};
    if(f.face>=6 || f.tint>2 || !f.texture[0] || f.texture[127])return false;
    std::string_view name=f.texture;
    if(name.size()==127)return false; // possibly truncated by the API
    int variant=0;
    if(auto hash=name.rfind('#');hash!=name.npos) {
        auto const end=name.data()+name.size();
        auto parsed=std::from_chars(name.data()+hash+1,end,variant);
        if(parsed.ec!=std::errc{} || parsed.ptr!=end || variant<0 || !hash)return false;
        name=name.substr(0,hash);
    }
    auto tile=lookup(name,variant);
    if(!tile.valid())return false;
    auto& old=skin.tiles[slots[f.face]];
    tile.flip=old.flip;
    if(f.tint==1)tile.rgba=0xffffffffu;
    if(f.tint==2)tile.rgba=f.tintRgba|0xff000000u;
    old=tile;
    return true;
}

// One state per cached source block, shared by all its live fragments.
// A declared texture can become available after the first atlas query.
struct PendingFaces {
    uint8_t mask{}, delay{}, wait{};
    bool due() noexcept {
        if(!mask)return false;
        if(wait){--wait;return false;}
        delay=delay<16?uint8_t(delay?delay*2:2):16;
        wait=uint8_t(delay-1);
        return true;
    }
};
struct FaceResult { unsigned mapped{},missing{}; };
template<class Lookup>
FaceResult applyFaces(draw::Skin& skin,Face const* entries,int count,PendingFaces& pending,Lookup&& lookup) {
    FaceResult result{};
    if(!entries || count<1 || count>6)return result;
    auto const retry=pending.mask;
    for(int i=0;i<count;++i) {
        auto const& f=entries[i];
        if(!f.texture[0])continue;
        if(f.face>=6){++result.missing;continue;}
        auto bit=uint8_t(1u<<f.face);
        if(retry && !(retry&bit))continue;
        if(apply(skin,f,lookup)){
            pending.mask&=uint8_t(~bit);
            ++result.mapped;
        }else{
            pending.mask|=bit;
            ++result.missing;
        }
    }
    if(!pending.mask)pending={};
    return result;
}

// A fragment has six projections. For multipart models use the largest
// textured quad along each normal, leaving unmatched sides untouched.
inline void project(Quad const* quads,int count,std::array<Face,6>& faces) {
    std::array<double,6> best{};
    for(int i=0;i<count;++i) {
        auto const& q=quads[i];
        if(!q.texture[0] || q.tint<0 || q.tint>2)continue;
        Vec n{q.normal[0],q.normal[1],q.normal[2]};
        if(!n.valid() || n.sq()<1.e-6)continue;
        auto p=[&](int v){return Vec{q.pos[v],q.pos[v+1],q.pos[v+2]};};
        double area=(p(3)-p(0)).cross(p(9)-p(0)).sq();
        unsigned side=(draw::face(n)+2)%6;
        if(!std::isfinite(area) || area<=best[side])continue;
        best[side]=area;
        auto& f=faces[side];
        f={uint8_t(side),uint8_t(q.tint),q.tintRgba,{}};
        std::copy_n(q.texture,128,f.texture);
    }
}
}
