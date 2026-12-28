#pragma once
#include <cstdint>

namespace physics_pro::liquid {
// At amount 4 a fresh stream can create 128 + 52 * 40 * 9 droplets.
// Keep the simulation limit separate from particle submission costs.
inline constexpr uint32_t maxCpuDroplets=20000;
inline constexpr uint32_t maxParticleDraws=4096;

template<class Producer,class Draw>
void stockParticles(Producer const& solver,Draw&& draw) {
    auto const count=solver.data().size();
    if(count<=maxParticleDraws) {
        solver.positions(draw);
        return;
    }
    // Sample across the entire ring, including freshly overwritten slots.
    auto phase=count/2;
    solver.positions([&](auto const& p){
        phase+=maxParticleDraws;
        if(phase<count) return;
        phase-=count;
        draw(p);
    });
}
}
