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
    char marker[rippleTag.size()]{};
    result.ripples=pack.seekg(-std::streamoff(length+rippleTag.size()),std::ios::end) &&
        pack.read(marker,sizeof(marker)) && std::string_view(marker,sizeof(marker))==rippleTag;
    if(result.ripples) {
        constexpr std::string_view relayTag="FPP-layered";
        char relay[relayTag.size()]{};
        result.relay=pack.seekg(-std::streamoff(length+rippleTag.size()+relayTag.size()),std::ios::end) &&
            pack.read(relay,sizeof(relay)) && std::string_view(relay,sizeof(relay))==relayTag;
    }
    output=result;
    return true;
}
}
