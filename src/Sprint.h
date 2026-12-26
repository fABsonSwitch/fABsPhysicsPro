#pragma once
#include "Wake.h"
#include <cstdint>

namespace physics_pro {
struct DebrisConfig {
    int version = 1;
    bool sprintingPhysicsParticles = true;
    double blockPhysicsRange = 96.;
};
struct SprintBody {
    Vector feet;
    double width;
    bool sprinting, grounded, moving, submerged, passenger, spectator;
};
struct GroundPoint { int x, y, z; };
struct TerrainChip {
    Vector position, velocityPerSecond;
    float scale;
};

inline bool eligible(SprintBody const& runner, Vector view, DebrisConfig const& config, GroundPoint& ground) {
    auto const& p = runner.feet;
    if (!config.sprintingPhysicsParticles || !runner.sprinting || !runner.grounded || !runner.moving ||
        runner.submerged || runner.passenger || runner.spectator || !std::isfinite(config.blockPhysicsRange) ||
        !(config.blockPhysicsRange > 0 && runner.width > 0 && std::isfinite(runner.width)) ||
        !(std::abs(p.x) < INT32_MAX/2 && std::abs(p.y) < INT32_MAX/2 && std::abs(p.z) < INT32_MAX/2)) return false;
    double const dx = p.x - view.x, dy = p.y - view.y, dz = p.z - view.z;
    if (!(dx*dx + dy*dy + dz*dz < config.blockPhysicsRange * config.blockPhysicsRange)) return false;
    ground = {int(std::floor(p.x)), int(std::floor(p.y - double(0.2f))), int(std::floor(p.z))};
    return true;
}

// MixinEntity.spawnSprintParticle and ParticleSpawner's PhysX linear launch.
// Bedrock's block-aware emitter consumes speed and radius. It owns sprite rotation.
template<class Random>
TerrainChip sprintChip(SprintBody const& runner, Random&& unit) {
    auto const& p = runner.feet;
    Vector pos{p.x + (unit()-0.5)*runner.width, p.y + 0.1, p.z + (unit()-0.5)*runner.width};
    float const size = float(unit())*0.06f + 0.11f;
    float const x = (float(unit())-0.5f)*0.4f;
    float const y = 0.3f + float(unit())*0.4f;
    float const z = (float(unit())-0.5f)*0.4f;
    float const launch = 3.f / std::sqrt(x*x+y*y+z*z);
    return {pos, {x*launch,y*launch,z*launch}, size};
}
}
