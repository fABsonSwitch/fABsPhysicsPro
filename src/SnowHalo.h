#pragma once
#include "SnowTerrain.h"
#include <array>
#include <cstdint>

namespace physics_pro::snow_terrain {
// One direct-mapped cache per meshing worker. A slot collision is a miss.
// A cached track belongs only to the immutable revision that supplied it.
class HaloCache {
    struct Slot {
        Cell key{};
        Input value{};
        uint32_t stamp{};
    };
    // Fit an entire 16x16 section and its border in either iteration order.
    std::array<Slot,32*4*32> slots{};
    uint64_t epoch{},revision{},generation{};
    uintptr_t source{};
    uint32_t stamp{};
public:
    void begin(uintptr_t region,uint64_t tick,uint64_t scene,uint64_t tracks) {
        if(stamp && source==region && epoch==tick && generation==scene && revision==tracks) return;
        source=region;epoch=tick;generation=scene;revision=tracks;
        if(++stamp==0) {slots={};stamp=1;}
    }
    template<class Load> Input read(Cell p,Load&& load) {
        auto& entry=slots[(unsigned(p[0])&31u) | ((unsigned(p[1])&3u)<<5) | ((unsigned(p[2])&31u)<<7)];
        if(entry.stamp==stamp && entry.key==p) return entry.value;
        auto const result=load(p);
        entry={p,result,stamp};
        return result;
    }
};
}
