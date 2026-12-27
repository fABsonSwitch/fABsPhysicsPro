#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace physics_pro {
// In Bedrock a stock chest boat at yaw zero has its stern to the west.
// Java and the wave API measure yaw from +Z. Registered boats keep API yaw.
constexpr float stockBoatHeading(float bedrockYaw) { return bedrockYaw-90.f; }
struct Vector { double x, y, z; };
struct WakeInput {
    Vector position, previous, velocity, forward;
    double yawDegrees, surfaceOffset;
    bool inWater, inPhysicsAir;
};
enum class SplashKind { Regular, Small };
struct Splash { Vector position, velocity; SplashKind kind=SplashKind::Regular; };

inline bool finiteSplashVector(Vector v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Client interpolation advances unoccupied boats even when the reported
// horizontal velocity is zero. Never use a teleport as a spray impulse.
inline void recoverRemoteMotion(WakeInput& boat) {
    if (boat.velocity.x != 0. || boat.velocity.z != 0.) return;
    double const x=boat.position.x-boat.previous.x, z=boat.position.z-boat.previous.z;
    if (!std::isfinite(x) || !std::isfinite(z) || x*x+z*z>4.) {
        boat.previous=boat.position;
        return;
    }
    boat.velocity.x=x;
    boat.velocity.z=z;
}

// OceanSplashParticle and SmallOceanSplashParticle, v190b. Renderer-neutral
// parameters, with a separate random stream from the emission decisions.
struct SplashStyle {
    float size, collisionSize, gravity, roll, spin, baseAlpha;
    int lifetime;
    static constexpr Vector color{0.92f,0.97f,1.f};
    static constexpr float friction=0.96f;
    struct Frame { float size, alpha, roll; };

    Frame frame(int age,float partial) const {
        auto smooth=[](float a,float b,float t) {
            float const u=std::clamp((t-a)/(b-a),0.f,1.f);
            return u*u*(3.f-2.f*u);
        };
        if(age<0 || age>lifetime || lifetime<=0 || !std::isfinite(partial)) return {};
        float const delta=std::clamp(partial,0.f,1.f);
        float const t=std::clamp((float(age)+delta)/float(lifetime),0.f,1.f);
        float const scale=(.78f+.3f*smooth(0,.35f,t))*(1.f-.25f*smooth(.6f,1,t));
        float const opacity=smooth(0,.08f,t)*(1.f-smooth(.18f,1,t))*baseAlpha;
        // Particle.tick advances roll before moving and before the age test.
        float const turns=age ? float(age-1)+delta : 0.f;
        return {size*scale,opacity,roll+turns*spin};
    }
};

// unit() is a float in [0,1), bounded(n) is an integer in [0,n).
template<class Random,class Bounded>
SplashStyle splashStyle(SplashKind kind,float alpha,Random&& unit,Bounded&& bounded) {
    SplashStyle s{};
    s.size=.28f+float(unit())*.55f;
    s.collisionSize=.08f;
    s.lifetime=11+bounded(9);
    s.gravity=.72f+float(unit())*.2f;
    s.roll=float(unit())*std::numbers::pi_v<float>*2.f;
    s.spin=(float(unit())-.5f)*.045f;
    s.baseAlpha=(std::isfinite(alpha)?std::clamp(alpha,0.f,1.f):0.f)*(.8f+float(unit())*.2f);
    if(kind==SplashKind::Small) {
        // Java initializes the regular particle before replacing these fields.
        s.size=.14f+float(unit())*.24f;
        s.collisionSize=.035f;
        s.lifetime=8+bounded(7);
        s.gravity=.8f;
    }
    return s;
}

// v190b 26.4 MixinBoat.tick. Call on the visual client only, once per tick.
template <class Random, class Emit>
void emitWake(WakeInput const& boat, Random&& unit, Emit&& emit) {
    if (!boat.inWater || boat.inPhysicsAir) return;
    auto const& p = boat.position;
    if (!finiteSplashVector(p) || !finiteSplashVector(boat.forward) ||
        !std::isfinite(boat.yawDegrees) || !std::isfinite(boat.surfaceOffset)) return;
    double const dx = p.x - boat.previous.x;
    double const dz = p.z - boat.previous.z;
    double const travel = std::sqrt(dx*dx + dz*dz);
    if (!(travel >= 0.1) || !std::isfinite(travel)) return;
    double const speed = std::sqrt(boat.velocity.x*boat.velocity.x + boat.velocity.z*boat.velocity.z);
    if (!std::isfinite(speed)) return;
    double const yaw = boat.yawDegrees * std::numbers::pi / 180.;
    double const c = std::cos(yaw), s = std::sin(yaw);
    auto edge = [&](double side) -> Vector {
        return {side*c - 0.5*s, 0., side*s + 0.5*c};
    };
    auto first = edge(0.6), second = edge(-0.6);
    auto jitter = [&](double scale) { return (unit() - 0.5) * scale; };
    auto spawn = [&](double x, double z, double vx, double vz, double spread) {
        Splash const splash{
            {p.x + x + jitter(0.3), p.y + boat.surfaceOffset + 0.35 + unit()*0.2, p.z + z + jitter(0.3)},
            {vx + jitter(spread), 0.1 + jitter(0.1), vz + jitter(spread)}, SplashKind::Small
        };
        if (finiteSplashVector(splash.position) && finiteSplashVector(splash.velocity)) emit(splash);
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
