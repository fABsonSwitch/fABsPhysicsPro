#pragma once
#include "RippleBridge.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

// Three effect markers carry the ocean controls to the exported water shader.
// Values travel as whole hundredths. The simulation must use the snapped
// controls returned here, never the unrounded settings.
namespace physics_pro::ocean_packets {
using Marker=ripple::Marker;
struct Controls {
    float height=1.f,speed=1.f,scale=1.f;
    float clear=0.f,rain=.75f,thunder=.25f;
    float foamAmount=.8f,foamOpacity=.5f;
    float weather(float rainLevel,float thunderLevel) const {
        return std::max(0.f,clear+rain*rainLevel+thunder*thunderLevel);
    }
    bool operator==(Controls const&) const=default;
};
enum Kind : uint32_t {Motion,Foam,Weather};
inline constexpr uint32_t red=251,firstGreen=141,alpha=253;

struct Codes {
    uint32_t height,speed,scale,clear,rain,thunder,foamAmount,foamOpacity;
};
// Multiplication by the float constant is also the shader's decoding step.
inline float value(uint32_t hundredths) {return float(hundredths)*.01f;}

inline std::optional<Codes> codes(Controls const& c) {
    bool ok=true;
    auto pack=[&](float x,uint32_t low,uint32_t high) {
        double const n=std::round(double(x)*100.);
        // Reject NaN, infinity and values outside the v190b slider range.
        if(!(n>=low && n<=high)) {ok=false;return 0u;}
        return uint32_t(n);
    };
    Codes const result{pack(c.height,0,200),pack(c.speed,0,300),pack(c.scale,10,200),
        pack(c.clear,0,300),pack(c.rain,0,300),pack(c.thunder,0,300),
        pack(c.foamAmount,0,200),pack(c.foamOpacity,0,200)};
    return ok ? std::optional(result) : std::nullopt;
}
inline Controls controls(Codes const& c) {
    return {value(c.height),value(c.speed),value(c.scale),value(c.clear),value(c.rain),value(c.thunder),
            value(c.foamAmount),value(c.foamOpacity)};
}
inline std::optional<Controls> snapped(Controls const& c) {
    auto const packed=codes(c);
    return packed ? std::optional(controls(*packed)) : std::nullopt;
}

// 27 payload bits: ten per UV tile and seven in blue, whose high bit stays set.
inline Marker packet(Kind kind,uint32_t bits) {
    return {2.f*float(bits&1023u),2.f*float((bits>>10)&1023u),float(red)/255.f,
            float(firstGreen+kind)/255.f,float(128u+((bits>>20)&127u))/255.f,float(alpha)/255.f};
}
inline std::array<Marker,3> packets(Codes const& c) {
    return {packet(Motion,c.height|c.speed<<8|c.scale<<17),
            packet(Foam,c.foamAmount|c.foamOpacity<<8),
            packet(Weather,c.clear|c.rain<<9|c.thunder<<18)};
}
inline std::optional<std::array<Marker,3>> packets(Controls const& c) {
    auto const packed=codes(c);
    return packed ? std::optional(packets(*packed)) : std::nullopt;
}
}
