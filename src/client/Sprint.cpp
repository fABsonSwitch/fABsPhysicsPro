#include "client/Effects.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"

namespace physics_pro {
Actor* cameraActor(Level& level) {
    auto client = ll::service::getClientInstance();
    if (!client) return nullptr;
    auto* target = client->getCameraTargetActor();
    if (!target) target = client->getCameraActor();
    return target && &target->getLevel() == &level ? target : nullptr;
}

void sprintDebris(Level& level, Actor& actor, Vector eye, DebrisConfig const& config, float (*unit)()) {
    auto const feet = actor.getFeetPos();
    auto const& bounds = actor.getAABB();
    auto const& motion = actor.getPosDelta();
    SprintBody const runner{{feet.x,feet.y,feet.z}, bounds.max.x-bounds.min.x,
                            true, actor.isOnGround(), motion.x != 0 || motion.z != 0,
                            actor.isSwimming(), actor.getVehicle() != nullptr,
                            actor.isPlayer() && actor.isSpectator()};
    GroundPoint point{};
    if (!eligible(runner,eye,config,point)) return;
    auto& blocks = actor.getDimension().getBlockSourceFromMainChunkSource();
    BlockPos const ground{point.x,point.y,point.z};
    if (point.y < blocks.getMinHeight() || point.y >= blocks.getMaxHeight() ||
        !blocks.hasChunksAt(ground,0,false)) return;
    auto const& block = blocks.getBlock(ground);
    if (!block.getMaterial().mSolid || block.getMaterial().mLiquid || block.isAir()) return;
    auto const chip = sprintChip(runner, unit);
    auto const& v = chip.velocityPerSecond;
    auto const& p = chip.position;
    float const speed = float(std::hypot(v.x,v.y,v.z) / 20.);
    level.addTerrainParticleEffect(ground, block, Vec3{float(p.x),float(p.y),float(p.z)},
                                   1.f, speed, chip.scale * 0.5f);
}
}
