#pragma once
#include "RippleKernel.h"
#include <optional>

namespace physics_pro::ripple {
inline constexpr char markerEffect[]="fabsphysicspro:ripple_signal";
struct Marker {
    float u,v,r,g,b,a; // atlas units for UV and normalized RGBA
};

struct WindMarker {
    uint32_t code;
    explicit WindMarker(float heading)
        : code(uint32_t(std::round(double(heading)*(1048576./360.)))&1048575u) {}
    float degrees() const {return float(code)*(360.f/1048576.f);}
    Marker packet() const {
        return {2.f*(code&1023u),2.f*(code>>10),251.f/255.f,139.f/255.f,243.f/255.f,253.f/255.f};
    }
};

// Two UV fields plus seven high bits carry the integrated ocean time in
// 1/256 seconds. Stop sending at the limit instead of wrapping a running sea.
inline std::optional<Marker> phaseMarker(double seconds,bool enhanced) {
    if(!(seconds>=0. && seconds<524288.)) return {};
    auto const code=uint32_t(seconds*256.);
    return Marker{2.f*(code&1023u),2.f*((code>>10)&1023u),251.f/255.f,140.f/255.f,
                  float(128u+(code>>20))/255.f,(enhanced?253.f:252.f)/255.f};
}

// Only sent to adapters that advertise a pause receiver. UV and blue
// encode time zero. Alpha 251 decodes to a negative mode in the receiver.
inline constexpr Marker pauseMarker() {
    return {0.f,0.f,251.f/255.f,140.f/255.f,128.f/255.f,251.f/255.f};
}

// One texel per Surface v1 slot and a separate bank for adjacent sequences.
// The first protocol accepts only the three existing Java profile pairs.
inline std::optional<Marker> marker(FppRippleV1 const& p,uint64_t sequence,uint32_t slot) {
    if(!valid(p) || slot>=FPP_MAX_RIPPLES_V1 || p.reserved || p.strength>=0 ||
       p.strength< -1.f || p.radius>15.984375f) return {};
    auto almostEqual=[](float a,float b){return std::abs(a-b)<1.e-5f;};
    float const soft=p.kind==FPP_RAIN_RIPPLE ? .2f : p.kind==FPP_BOAT_RIPPLE ? .38f : .28f;
    float const width=p.kind==FPP_RAIN_RIPPLE ? .25f : p.kind==FPP_BOAT_RIPPLE ? .64f : .42f;
    if(!almostEqual(soft,p.softness) || !almostEqual(width,p.width)) return {};
    auto const index=uint32_t(sequence%2)*FPP_MAX_RIPPLES_V1+slot;
    auto const radius=std::round(p.radius*64.f);
    auto const pressure=std::round(-p.strength*255.f);
    if(radius<1.f || pressure<1.f) return {};
    return Marker{2.f*index,2.f*radius,251.f/255.f,(131.f+p.kind)/255.f,
                  pressure/255.f,(128.f+float(sequence%128))/255.f};
}
}
