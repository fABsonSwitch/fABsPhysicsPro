#pragma once
#include "Precipitation.h"
#include "WeatherScene.h"
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace physics_pro::weather_particles {
constexpr size_t population=9492, batchLimit=4096;
struct Axis {float x{},y{},z{};};
struct Basis {Axis right{1,0,0},up{0,1,0},normal{0,0,1};};
struct Light {uint8_t sky{},block{};float daylight{};};
struct Row {
    Vector previous,delta;
    Basis basis{};
    float size{},u0{},v0{},u1{},v1{};
    uint32_t argb{},kind{},seed{};
    Light light{};
    uint64_t order{};
};
inline uint32_t scramble(uint32_t k) {
    k^=k>>16;k*=0x7feb352dU;k^=k>>15;k*=0x846ca68bU;k^=k>>16;
    return k;
}
inline Basis rotation(WeatherRotation q) {
    return {{1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.w*q.z),2*(q.x*q.z-q.w*q.y)},
            {2*(q.x*q.y-q.w*q.z),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.w*q.x)},
            {2*(q.x*q.z+q.w*q.y),2*(q.y*q.z-q.w*q.x),1-2*(q.x*q.x+q.y*q.y)}};
}
inline std::optional<Row> prepare(FppPrecipitationV1 const& p,uint32_t seed,Row const* previous=nullptr) {
    if(!(p.quad_size>0 && p.quad_size<=1) || !(p.argb>>24) ||
       (p.kind!=FPP_RAIN && p.kind!=FPP_SNOW && p.kind!=FPP_DUST)) return {};
    auto finite=[](double x,double y,double z) {
        return std::abs(x)<=30000064 && std::abs(z)<=30000064 && std::abs(y)<=65536;
    };
    if(!finite(p.x,p.y,p.z) || !finite(p.previous_x,p.previous_y,p.previous_z)) return {};
    Row out{};
    out.previous={p.previous_x,p.previous_y,p.previous_z};
    out.delta={p.x-p.previous_x,p.y-p.previous_y,p.z-p.previous_z};
    out.argb=p.argb;out.size=p.quad_size;out.kind=p.kind;out.seed=seed;
    // A surviving raindrop keeps its velocity and roll. Reuse its basis only
    // for an exact match, including roundoff in the actual displacement.
    if(previous && previous->seed==seed && previous->kind==p.kind &&
       previous->delta.x==out.delta.x && previous->delta.y==out.delta.y && previous->delta.z==out.delta.z) {
        out.u0=previous->u0;out.u1=previous->u1;out.v0=previous->v0;out.v1=previous->v1;
        out.basis=previous->basis;
        return out;
    }
    auto const variant=scramble(seed^0x94d049bbu);
    unsigned const tile=p.kind==FPP_RAIN ? variant%5 : p.kind==FPP_SNOW ? 5+variant%4 : 9;
    out.u0=float(8+48*(tile%5))/256.f;out.u1=out.u0+32.f/256;
    out.v0=float(8+48*(tile/5))/128.f;out.v1=out.v0+32.f/128;
    if(p.kind==FPP_RAIN) {
        float const roll=float(scramble(seed)>>8)/16777216.f;
        out.basis=rotation(weather_detail::rainRotation(out.delta,roll));
    }
    return out;
}
struct Pose {Vector world;Basis basis;};
inline Vector center(Row const& row,float t) {
    auto const& p=row.previous;
    auto const& v=row.delta;
    return {p.x+v.x*t,p.y+v.y*t,p.z+v.z*t};
}
inline Pose interpolate(Row const& row,Vector eye,float t) {
    Pose out{center(row,t),row.basis};
    if(row.kind==FPP_RAIN) {
        auto const& n=row.basis.normal;
        auto const& w=out.world;
        if(n.x*(w.x-eye.x)+n.y*(w.y-eye.y)+n.z*(w.z-eye.z)>=0.) {
            auto reverse=[](Axis a){return Axis{-a.x,-a.y,-a.z};};
            out.basis.right=reverse(row.basis.right);
            out.basis.normal=reverse(n);
        }
    }
    return out;
}
template<class Lookup>
void append(std::vector<Row>& out,FppPrecipitationV1 const& item,uint32_t seed,Lookup& light,
            Row const* prior=nullptr,uint64_t order=0) {
    auto row=prepare(item,seed,prior);
    if(!row)return;
    auto const l=light(row->previous);
    if(!l || l->sky>15 || l->block>15 || !(l->daylight>=0 && l->daylight<=1))return;
    row->light=*l;
    row->order=order;
    out.emplace_back(*row);
}
template<class Lookup>
bool collect(std::vector<Row>& out,WeatherScene const& scene,Lookup&& light,std::span<Row const> previous={}) {
    out.clear();
    auto const count=size_t(scene.liveCount());
    if(count>population)return false;
    out.reserve(count);
    // Stable spawn order is independent of replay seeds. A linear merge
    // tolerates expired particles and skipped light reads on either tick.
    size_t cursor=0;
    scene.forEachParticle([&](auto const& item,uint32_t seed,uint64_t order){
        while(cursor<previous.size() && previous[cursor].order<order)++cursor;
        auto const* prior=cursor<previous.size() && previous[cursor].order==order ? &previous[cursor] : nullptr;
        append(out,item,seed,light,prior,order);
    });
    return true;
}
template<class Lookup>
bool collect(std::vector<Row>& out,std::span<FppPrecipitationV1 const> input,
             std::span<uint32_t const> seeds,Lookup&& light) {
    out.clear();
    if(input.size()>population || (!seeds.empty() && seeds.size()!=input.size())) return false;
    out.reserve(input.size());
    for(size_t i=0;i<input.size();++i) {
        auto const& item=input[i];
        append(out,item,seeds.empty()?item.argb^item.kind:seeds[i],light);
    }
    return true;
}
}
