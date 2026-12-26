#pragma once
#include "Wake.h"
#include <algorithm>
#include <cstdint>
#include <unordered_map>

namespace physics_pro {

// The client SDK exposes no callable doEnterWaterSplashEffect implementation.
// Derive the edge from two consecutive observations without retaining Actor pointers.
class WaterContacts {
    struct Sample {
        bool wet, seen;
    };
    std::unordered_map<std::uint64_t, Sample> actors;
    std::uintptr_t world{};
public:
    void begin(std::uintptr_t currentWorld) {
        if (world != currentWorld) {
            actors.clear();
            world = currentWorld;
        }
    }

    bool observe(std::uint64_t id, bool wet) {
        if (!id) return false;
        auto [i, first] = actors.try_emplace(id, Sample{wet, true});
        bool entered = !first && !i->second.seen && !i->second.wet && wet;
        i->second = {wet, true};
        return entered;
    }

    void finish() {
        for (auto i = actors.begin(); i != actors.end();) {
            if (!i->second.seen) i = actors.erase(i);
            else {
                i->second.seen = false;
                ++i;
            }
        }
    }
};

struct Impact {
    int count;
    double strength;
};

inline Impact waterImpact(double verticalSpeed) {
    double const speed = std::abs(verticalSpeed);
    if (!std::isfinite(speed) || speed < 0.25) return {};
    double const fraction = std::clamp((speed - 0.1) / (2.0 - 0.1), 0., 1.);
    return {static_cast<int>(10. + fraction * (75. - 10.)), 0.075 + fraction * (0.5 - 0.075)};
}

// MixinEntity.spawnSplashParticles -> OceanWorld.createWaterSplash.
// Entry uses radius 0.25 and zero inherited velocity in both v190b loaders.
template <class Random, class Emit>
void emitImpact(Vector origin, Impact impact, double scale, Vector inherited, Random&& unit, Emit&& emit) {
    auto const [count, strength] = impact;
    if (!count) return;
    double const lift = 0.65 + 0.55 * std::sqrt(strength);
    auto jitter = [&] { return (unit() - 0.5) * 0.3; };
    for (int i = 0; i < count; ++i) {
        double const angle = 2.0 * std::numbers::pi * unit();
        double const radius = 0.4 + 0.6 * std::sqrt(double(unit()));
        double const x = std::cos(angle) * radius;
        double const z = std::sin(angle) * radius;
        double const vy = (0.11 + unit()*0.14) * lift * (i % 3 == 0 ? 1.25 : 1.0);
        emit(Splash{
            {origin.x + x*scale + jitter(), origin.y + unit()*0.4, origin.z + z*scale + jitter()},
            {x*0.2*strength + jitter() + inherited.x, vy + inherited.y, z*0.2*strength + jitter() + inherited.z}
        });
    }
}

template <class Random, class Emit>
void emitEntry(Vector origin, double verticalSpeed, Random&& unit, Emit&& emit) {
    emitImpact(origin, waterImpact(verticalSpeed), 0.25, {}, unit, emit);
}
}
