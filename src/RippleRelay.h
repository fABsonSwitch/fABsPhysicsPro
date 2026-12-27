#pragma once
#include "RippleBridge.h"
#include "Waterline.h"
#include <array>

namespace physics_pro::ripple {
inline constexpr int lowest=-64,highest=319;
inline constexpr unsigned relaySlots=3;
inline bool finite(Camera p) {
    return std::abs(p.x)<=30000032. && std::abs(p.z)<=30000032. && std::abs(p.y)<=100000.;
}
inline std::optional<FppRippleV1> explosion(Camera p,bool water,bool enabled=true) {
    if(!enabled || !water || !finite(p)) return {};
    // Both 26.4 ClientboundExplodePacket handlers set strength=5.
    return FppRippleV1{p.x,p.y,p.z,-1.f,10.f,.28f,.42f,FPP_RADIAL,0};
}
inline bool inField(FppRippleV1 const& e,Camera eye) {
    return valid(e) && finite(eye) && std::abs(e.y-eye.y)<=100. && std::abs(e.x-eye.x)<range+e.radius &&
        std::abs(e.z-eye.z)<range+e.radius;
}
inline std::optional<Camera> carrier(Camera eye,Camera forward) {
    double const length=std::sqrt(forward.x*forward.x+forward.y*forward.y+forward.z*forward.z);
    if(!finite(eye) || !std::isfinite(length) || length<1.e-6) return {};
    double const d=2./length;
    return Camera{eye.x+forward.x*d,eye.y+forward.y*d,eye.z+forward.z*d};
}

// Java's insertion order is supplied by the caller when layer IDs are known.
template<class Layers,class Query>
std::optional<int> firstLayer(FppRippleV1 const& e,double oceanHeight,Layers const& ys,Query&& column) {
    if(!valid(e) || !(oceanHeight>=0 && oceanHeight<=64.)) return {};
    for(int y:ys) {
        if(y<lowest || y>highest || std::abs(e.y-y)>2.+.5*oceanHeight) continue;
        if(waterline::contains(e.y-y,oceanHeight+4.,column(y))) return y;
    }
    return {};
}
// Loaded-cell reader uses OceanMask codes. Only trace the event column far
// enough to evaluate its signed eligibility and the four neighboring levels.
template<class Read>
std::optional<int> resolve(FppRippleV1 const& e,double oceanHeight,Read&& read) {
    if(!valid(e) || !finite({e.x,e.y,e.z}) || !(oceanHeight>=0 && oceanHeight<=64.)) return {};
    int const x=int(std::floor(e.x)),z=int(std::floor(e.z));
    int const start=std::max(lowest,int(std::ceil(e.y-2.-.5*oceanHeight)));
    int const end=std::min(highest,int(std::floor(e.y+2.+.5*oceanHeight)));
    for(int y=start;y<=end;++y) {
        int const k=read(x,y,z);
        if((k<=0 && k!=-2) || read(x,y+1,z)!=0) continue;
        int const reach=std::min(32,std::max(2,int(std::abs(e.y-y))+1));
        auto const column=classic::measureColumn(x,y,z,reach,true,read);
        if(waterline::contains(e.y-y,oceanHeight+4.,column)) return y;
    }
    return {};
}

// The three ordinary RP billboards are co-located in front of the camera.
// The payload is independent of their world position. Modulo-128 signed
// reconstruction is unambiguous within the 64-block field plus a 16-block rim.
struct RelayPacket { std::array<Marker,3> parts; };
inline std::optional<RelayPacket> encodeRelay(FppRippleV1 const& e,int layerY,uint64_t sequence,
                                             uint32_t slot,Camera eye) {
    if(layerY<lowest || layerY>highest || !inField(e,eye)) return {};
    auto p=marker(e,sequence,slot);
    if(!p) return {};
    p->g=(134.f+e.kind)/255.f;
    unsigned const y=unsigned(layerY-lowest);
    auto coordinate=[&](double v,unsigned yBits,float tag) {
        auto const low=uint32_t(std::llround(std::remainder(v,128.)*64.))&8191u;
        auto const data=low|(yBits<<13);
        return Marker{p->u,float((data&1023u)*2),p->r,tag/255.f,float(data>>10)/255.f,p->a};
    };
    return RelayPacket{{*p,coordinate(e.x,y&31u,137.f),coordinate(e.z,y>>5,138.f)}};
}

struct LayerSet {
    std::array<int,relaySlots> levels{};
    unsigned count=0;
    void consider(int y,double eyeY) {
        if(y<lowest || y>highest || !std::isfinite(eyeY)) return;
        auto distance=[&](int h){return std::abs(eyeY-(double(h)+.8888888));};
        unsigned far=0;
        for(unsigned i=0;i<count;++i) {
            if(levels[i]==y) return;
            if(distance(levels[i])>distance(levels[far])) far=i;
        }
        if(count<relaySlots) levels[count++]=y;
        else if(distance(y)<distance(levels[far])) levels[far]=y;
    }
};
}
