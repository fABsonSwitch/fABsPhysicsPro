#pragma once
#include <cmath>
#include <numbers>

namespace physics_pro {
struct Vector { double x, y, z; };
struct WakeInput {
    Vector position, previous, velocity, forward;
    double yawDegrees, surfaceOffset;
    bool inWater, inPhysicsAir;
};
struct Splash { Vector position, velocity; };

// v190b 26.4 MixinBoat.tick. Call on the visual client only, once per tick.
template <class Random, class Emit>
void emitWake(WakeInput const& boat, Random&& unit, Emit&& emit) {
    if (!boat.inWater || boat.inPhysicsAir) return;
    auto const& p = boat.position;
    double const dx = p.x - boat.previous.x;
    double const dz = p.z - boat.previous.z;
    double const travel = std::sqrt(dx*dx + dz*dz);
    if (!(travel >= 0.1) || !std::isfinite(travel)) return;
    double const speed = std::hypot(boat.velocity.x, boat.velocity.z);
    double const yaw = boat.yawDegrees * std::numbers::pi / 180.;
    double const c = std::cos(yaw), s = std::sin(yaw);
    auto edge = [&](double side) -> Vector {
        return {side*c - 0.5*s, 0., side*s + 0.5*c};
    };
    auto first = edge(0.6), second = edge(-0.6);
    auto jitter = [&](double scale) { return (unit() - 0.5) * scale; };
    auto spawn = [&](double x, double z, double vx, double vz, double spread) {
        emit(Splash{
            {p.x + x + jitter(0.3), p.y + boat.surfaceOffset + 0.35 + unit()*0.2, p.z + z + jitter(0.3)},
            {vx + jitter(spread), 0.1 + jitter(0.1), vz + jitter(spread)}
        });
    };
    for (int i = 0; i < 5; ++i)
        if (travel > unit()) spawn(first.x, first.z, c*0.04, s*0.04, 0.1);
    // The second side alone is scaled by horizontal velocity in both supplied loaders.
    for (int i = 0; i < 5; ++i)
        if (travel > unit()) spawn(second.x, second.z, -c*0.04*speed, -s*0.04*speed, 0.1);
    for (int i = 0; i < 8; ++i) {
        if (travel <= unit()) continue;
        double const t = unit();
        spawn(first.x + t*(second.x - first.x), first.z + t*(second.z - first.z),
              boat.forward.x*speed*1.15, boat.forward.z*speed*1.15, 0.3);
    }
}
}
