#pragma once
#include "SurfaceClock.h"
#include <cmath>
#include <cstring>
#include <istream>
#include <string_view>

namespace physics_pro {
inline bool readOceanTag(std::istream& pack,ExportedOcean& output) {
    constexpr std::string_view classic="fABsPhysicsPro/Bliss-depth-v2";
    constexpr std::string_view spectral="fABsPhysicsPro/Bliss-fft-v1";
    constexpr std::string_view rippleTag="FPP-ripples";
    const auto suffix=[&](std::string_view sig) {
        char data[64]{};
        pack.clear();
        return pack.seekg(-std::streamoff(sig.size()),std::ios::end) &&
            pack.read(data,std::streamsize(sig.size())) && std::string_view(data,sig.size())==sig;
    };
    if(suffix("fABsPhysicsPro/Bliss-depth-v1")) {
        output={};
        return true;
    }
    auto const fft=suffix(spectral);
    if(!fft && !suffix(classic)) return false;
    auto const length=(fft ? spectral.size()+16 : classic.size()+8);
    ExportedOcean result{};
    result.tickClock=true;
    auto read=[&](auto& v){return bool(pack.read(reinterpret_cast<char*>(&v),sizeof(v)));};
    if(!pack.seekg(-std::streamoff(length),std::ios::end) ||
        !read(result.originX) || !read(result.originZ)) return false;
    for(auto c:{result.originX,result.originZ}) if(c< -30000000 || c>30000000) return false;
    if(fft && (!read(result.heading) || !read(result.fftSide) ||
       !(result.heading>=0.f && result.heading<360.f) ||
       !(result.fftSide==64 || result.fftSide==128 || result.fftSide==256))) return false;
    auto offset=length;
    auto prefix=[&](std::string_view tag) {
        char buf[32]{};
        pack.clear();
        if(tag.size()>sizeof(buf) || !pack.seekg(-std::streamoff(offset+tag.size()),std::ios::end) ||
           !pack.read(buf,std::streamsize(tag.size())) || std::string_view(buf,tag.size())!=tag) return false;
        offset+=tag.size();
        return true;
    };
    result.controls=fft && prefix("FPP-tune1");
    result.pauseSignal=fft && prefix("FPP-hold");
    if(result.controls && !result.pauseSignal) return false;
    result.phaseSignal=fft && prefix("FPP-sync");
    if(result.pauseSignal && !result.phaseSignal) return false;
    result.windHeading=fft && prefix("FPP-wind");
    if(result.phaseSignal && !result.windHeading) return false;
    result.ripples=prefix(rippleTag);
    result.relay=result.ripples && prefix("FPP-layered");
    result.liquid=prefix("FPP-liquid");
    result.triangles=prefix("FPP-tris-v2");
    result.replayClock=result.controls && prefix("FPP-replay1");
    if(result.windHeading && !result.ripples) return false;
    output=result;
    return true;
}
}
