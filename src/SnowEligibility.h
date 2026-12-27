#pragma once
#include <cstdint>
#include <string_view>

namespace physics_pro::snow_terrain {
// Preserve identity across equal-depth replacements without changing FppSnowBlockV1.
enum class SnowKind : uint8_t { Unknown, Layer, Full, Powder, Grass, Podzol, Mycelium };
struct SnowSample {
    int layers;
    SnowKind kind;
    // Legacy readers report depth only. Zero denotes empty or unavailable terrain.
    constexpr SnowSample(int count=0,SnowKind source=SnowKind::Unknown) : layers(count),kind(source) {}
};

constexpr SnowKind snowKind(std::string_view name,bool snowyGround) {
    if(name.starts_with("minecraft:")) name.remove_prefix(10);
    if(name=="snow_layer") return SnowKind::Layer;
    if(name=="snow") return SnowKind::Full;
    if(name=="powder_snow") return SnowKind::Powder;
    if(snowyGround) {
        if(name=="grass_block" || name=="grass") return SnowKind::Grass;
        if(name=="podzol") return SnowKind::Podzol;
        if(name=="mycelium") return SnowKind::Mycelium;
    }
    return SnowKind::Unknown;
}

constexpr bool snowCandidate(std::string_view name,bool snowyGround) {
    return snowKind(name,snowyGround)!=SnowKind::Unknown;
}

// Vanilla Java SnowyBlock.SNOWY tests only the snow tag directly above.
// Caller must check availability first and return an empty name outside the world.
// A configured snow material and a snow-tagged block are distinct Java concepts.
template<class ReadAbove>
constexpr SnowSample sampleSnowBlock(std::string_view name,int layerCount,bool snowyGround,ReadAbove&& readAbove) {
    auto const kind=snowKind(name,snowyGround);
    switch(kind) {
        case SnowKind::Layer: return layerCount>=1 && layerCount<=8 ? SnowSample{layerCount,kind} : SnowSample{};
        case SnowKind::Full:
        case SnowKind::Powder: return {8,kind};
        case SnowKind::Grass:
        case SnowKind::Podzol:
        case SnowKind::Mycelium: return snowCandidate(readAbove(),false) ? SnowSample{8,kind} : SnowSample{};
        default: return {};
    }
}
}
