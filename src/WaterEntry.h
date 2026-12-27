#pragma once
#include "Wake.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <unordered_map>

namespace physics_pro {

// The client SDK exposes no callable doEnterWaterSplashEffect implementation.
// Derive the edge from two consecutive observations without retaining Actor pointers.
// Remote boat motion can arrive as interpolated positions with no velocity.
// Require consecutive downward samples before inferring entry speed. Neither
// one teleport nor an upward eye transition should create a landing plume.
struct HullSample {
    double height{};
    double delta{};
    bool valid{};
    void track(double y) {
        delta=valid && std::isfinite(y) ? y-height : 0.;
        height=y;
        valid=std::isfinite(y);
    }
    double entrySpeed(double y,double native) const {
        if(native!=0. || !valid || !(delta<0. && delta>=-4.)) return native;
        double const dy=y-height;
        return dy<0. && dy>=-4. && std::abs(dy-delta)<=.5 ? dy : native;
    }
};
class WaterContacts {
    struct Sample {
        bool wet, seen;
        std::optional<bool> eyesUnderWater;
        HullSample hull{};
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

    bool observe(std::uint64_t id, bool wet, std::optional<bool> eyesUnderWater={},
                 double hullHeight=0.,double* hullSpeed=nullptr) {
        if (!id) return false;
        auto [i, first] = actors.try_emplace(id, Sample{wet, true, eyesUnderWater});
        if (first && hullSpeed) i->second.hull.track(hullHeight);
        if (first || i->second.seen) return false;
        bool const entered = !i->second.wet && wet;
        // MixinEntity.isCausingSplash also fires on the eye's wet-to-dry edge.
        bool const surfaced = i->second.eyesUnderWater==true && eyesUnderWater==false;
        if(hullSpeed) {
            if(entered) *hullSpeed=i->second.hull.entrySpeed(hullHeight,*hullSpeed);
            i->second.hull.track(hullHeight);
        }
        i->second.wet=wet;
        i->second.seen=true;
        i->second.eyesUnderWater=eyesUnderWater;
        return entered || surfaced;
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
    // Entry uses getPhysicsYOffset(), landing uses the raw center sample.
    double surfaceOffset{};
};

inline Impact waterImpact(double verticalSpeed, double physicsOffset=0.) {
    double const speed = std::abs(verticalSpeed);
    if (!std::isfinite(speed) || !std::isfinite(physicsOffset) || speed < 0.25) return {};
    double const fraction = std::clamp((speed - 0.1) / (2.0 - 0.1), 0., 1.);
    return {static_cast<int>(10. + fraction * (75. - 10.)), 0.075 + fraction * (0.5 - 0.075),physicsOffset};
}

// Independent of the particle toggle. Both audio paths use the smoothed
// physics offset, including landings whose particles use the surface instead.
enum class ImpactKind { Entry, BoatLanding };
struct SplashCue { Vector position; float volume, pitch; };
inline std::optional<SplashCue> splashCue(ImpactKind kind,Impact impact,Vector feet,double physicsOffset,
                                         float volume,float randomUnit) {
    feet.y += physicsOffset;
    if (impact.count<=0 || !finiteSplashVector(feet) || !(impact.strength>0 && impact.strength<=1) ||
        !(volume>0 && std::isfinite(volume)) || !(randomUnit>=0.f && randomUnit<1.f)) return {};
    bool const landing=kind==ImpactKind::BoatLanding;
    float const gain=float(impact.strength)*(landing?.8f:1.f)*volume;
    float const pitch=landing ? randomUnit*.3f+.8f : randomUnit*.4f+.7f;
    return SplashCue{feet,gain,pitch};
}

// MixinEntity.spawnSplashParticles -> OceanWorld.createWaterSplash.
// Entry uses radius 0.25 and zero inherited velocity in both v190b loaders.
template <class Random, class Emit>
void emitImpact(Vector origin, Impact impact, double scale, Vector inherited, Random&& unit, Emit&& emit) {
    auto const [count, strength, surfaceOffset] = impact;
    origin.y += surfaceOffset;
    if (count<=0 || !std::isfinite(strength) || !std::isfinite(scale) ||
        !finiteSplashVector(origin) || !finiteSplashVector(inherited)) return;
    double const lift = 0.65 + 0.55 * std::sqrt(std::clamp(strength,0.,4.));
    auto jitter = [&] { return (unit() - 0.5) * 0.3; };
    for (int i = 0; i < count; ++i) {
        double const angle = 2.0 * std::numbers::pi * unit();
        double const radius = 0.4 + 0.6 * std::sqrt(double(unit()));
        double const x = std::cos(angle) * radius;
        double const z = std::sin(angle) * radius;
        bool const small = i % 3 == 0;
        double const vy = (0.11 + unit()*0.14) * lift * (small ? 1.25 : 1.0);
        Splash const splash{
            {origin.x + x*scale + jitter(), origin.y + unit()*0.4, origin.z + z*scale + jitter()},
            {x*0.2*strength + jitter() + inherited.x, vy + inherited.y, z*0.2*strength + jitter() + inherited.z},
            small ? SplashKind::Small : SplashKind::Regular
        };
        if (finiteSplashVector(splash.position) && finiteSplashVector(splash.velocity)) emit(splash);
    }
}

template <class Random, class Emit>
void emitEntry(Vector origin, double verticalSpeed, Random&& unit, Emit&& emit, double physicsOffset=0.) {
    emitImpact(origin, waterImpact(verticalSpeed, physicsOffset), 0.25, {}, unit, emit);
}
}
