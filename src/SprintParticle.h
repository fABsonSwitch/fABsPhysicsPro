#pragma once
#include "Sprint.h"
#include "BlockDebrisMining.h"

namespace physics_pro {
inline bool spawnSprintChip(debris::World& world,debris::Random& rng,TerrainChip const& chip,
                            std::string const& name,uint32_t data) {
    auto const& p=chip.position;
    auto const& v=chip.velocityPerSecond;
    debris::Break tile{};
    tile.name=name;
    tile.data=data;
    auto body=debris::mining::chip(tile,{p.x,p.y,p.z},chip.scale,rng,{});
    if(!body) return false;
    body->sprintParticle=true;
    body->velocity={v.x,v.y,v.z};
    body->angular={float(rng.unit())*4.f,float(rng.unit())*4.f,float(rng.unit())*4.f};
    return world.admitParticle(std::move(*body));
}
}
