#include "BlockDebrisCollapse.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/world/ServerLevelTickEvent.h"
#include "ll/api/event/server/ServerStoppingEvent.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/level/BlockDestroySound.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockChangeContext.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/block/actor/BlockActorType.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/block/ResourceDropsContext.h"
#include "mc/util/Random.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace physics_pro::debris::collapse {
namespace {
struct Area {
    Pos lo{},hi{};
    bool contains(Pos p) const {
        for(int i=0;i<3;++i) if(p[i]<lo[i] || p[i]>hi[i]) return false;
        return true;
    }
};
struct Chain {
    uintptr_t level,dimension;
    uint64_t actor;
    Plan plan;
    unsigned ticks=0;
};
Area area;
Rules settings;
bool terrain{},operatorsOnly=true;
int dimensionId{};
std::string levelId;
std::vector<Chain> queue;
ll::event::ListenerPtr tick,stop;
bool active{};
bool eligible(Player& player) {
    return player.isAlive() && !player.isSpectator() && !player.isAdventure() &&
        (!operatorsOnly || player.isOperator()) && int(player.getDimensionId())==dimensionId &&
        player.getLevel().getLevelId()==levelId;
}
bool simple(std::string_view name) {
    return name=="minecraft:oak_planks" || name=="minecraft:birch_planks" ||
        name=="minecraft:oak_log" || name=="minecraft:dirt" ||
        name=="minecraft:brick_block" || name=="minecraft:cobblestone";
}
Cell inspect(Player& player,BlockSource& region,Pos p) {
    if(p[1]<region.getMinHeight() || p[1]>=region.getMaxHeight()) return Cell::Unknown;
    BlockPos const pos{p[0],p[1],p[2]};
    if(!region.hasChunksAt(pos,0,false)) return Cell::Unknown;
    auto const& block=region.getBlock(pos);
    if(block.isAir()) return Cell::Air;
    auto const& type=block.getBlockType();
    auto const& name=block.getTypeName();
    auto const cell=classify(name);
    if(cell==Cell::Water || cell==Cell::Lava) return cell;
    if(cell==Cell::Protected || cell==Cell::Unknown) return Cell::Protected;
    if(!area.contains(p)) return cell==Cell::Web?Cell::Web:Cell::Protected;
    if(!terrain && !simple(name)) return Cell::Protected;
    auto const& extra=region.getExtraBlock(pos);
    auto const& liquid=region.getLiquidBlock(pos);
    if(!type.mIsVanilla || type.isContainerBlock() ||
       type.getBlockEntityType()!=BlockActorType::Undefined ||
       region.getBlockEntity(pos) || !extra.isAir() || liquid.getMaterial().mLiquid)
        return Cell::Protected;
    if(!region.checkBlockDestroyPermissions(player,pos,player.getSelectedItem(),false)) return Cell::Protected;
    return cell;
}

// Only the server thread owns the list. A client prediction never starts a chain.
LL_TYPE_INSTANCE_HOOK(
    Broken,ll::memory::HookPriority::Normal,GameMode,&GameMode::$destroyBlock,bool,
    BlockPos const& pos,unsigned char face
) {
    Player& player=mPlayer;
    auto& level=player.getLevel();
    Pos const p{pos.x,pos.y,pos.z};
    if(level.isClientSide() || !active || !area.contains(p) || !eligible(player) || queue.size()>=32)
        return origin(pos,face);
    auto& dimension=player.getDimension();
    auto& region=dimension.getBlockSourceFromMainChunkSource();
    auto const cell=inspect(player,region,p);
    if(cell!=Cell::Other && cell!=Cell::Web) return origin(pos,face);
    auto const id=player.getRuntimeID().rawID;
    bool const ok=origin(pos,face);
    if(ok && id && &player.getDimension()==&dimension && region.getBlock(pos).isAir()) {
        queue.push_back({reinterpret_cast<uintptr_t>(&level),reinterpret_cast<uintptr_t>(&dimension),
                         uint64_t(id),Plan(p,settings)});
        ll::mod::NativeMod::current()->getLogger().info("Collapse started after completed break");
    }
    return ok;
}

bool advance(Level& level,Chain& chain) {
    if(reinterpret_cast<uintptr_t>(&level)!=chain.level) return false;
    auto* player=level.findPlayer([&](Player const& p){return p.getRuntimeID().rawID==chain.actor;});
    if(!player || !eligible(*player) || reinterpret_cast<uintptr_t>(&player->getDimension())!=chain.dimension)
        return false;
    auto& region=player->getDimension().getBlockSourceFromMainChunkSource();
    auto read=[&](Pos p){return inspect(*player,region,p);};
    auto batch=chain.plan.step(read);
    unsigned removed=0;
    for(auto const& removal:batch.removals) {
        auto p=removal.block;
        auto below=p;
        --below[1];
        if(!area.contains(p) || !canFall(read(p),read(below))) break;
        BlockPos const pos{p[0],p[1],p[2]};
        auto const& block=region.getBlock(pos);
        // Vanilla block permutations are immutable. Only emit loot after a
        // confirmed removal so a denied destruction cannot duplicate items.
        if(!level.destroyBlock(region,pos,false,BlockChangeContext{},BlockDestroySound::Play)
            || !region.getBlock(pos).isAir()) break;
        if(removal.drop) {
            ResourceDropsContext context{ResourceDropsCause::PlayerMining,0.f,
                player->mItemInUse->mItem.get(),pos,player->getDimensionId(),region};
            block.spawnResources(region,pos,level.getRandom(),context,player);
        }
        ++removed;
    }
    if(batch.rounds) ll::mod::NativeMod::current()->getLogger().info(
        "Collapse tick {} rounds {} proposed {} removed {} drops {} limited {}",
        chain.ticks,batch.rounds,batch.removals.size(),removed,settings.dropBlocks,batch.limited);
    ++chain.ticks;
    return !batch.done && removed==batch.removals.size();
}
void step(ll::event::ServerLevelTickEvent& event) {
    if(!active || queue.empty() || event.level().isClientSide()) return;
    auto pending=std::move(queue);
    queue.clear();
    for(auto& chain:pending)
        if(advance(event.level(),chain) && queue.size()<32) queue.push_back(std::move(chain));
}
bool hooked{};
}
bool disable() {
    active=false;
    if(hooked && !Broken::unhook()) return false;
    hooked=false;
    for(auto* sub:{&tick,&stop}) if(*sub) {
        auto& bus=ll::event::EventBus::getInstance();
        if(!bus.removeListener(*sub) && bus.hasListener(*sub)) return false;
        sub->reset();
    }
    queue.clear();
    return true;
}
bool enable() {
    if(active) return true;
    auto& mod=*ll::mod::NativeMod::current();
    try {
        auto path=mod.getConfigDir()/"collapse.json";
        if(!std::filesystem::exists(path)) return true;
        auto data=nlohmann::json::parse(std::ifstream(path));
        if(!data.at("enabled").get<bool>()) return true;
        levelId=data.at("levelId").get<std::string>();
        if(levelId.empty()) return false;
        auto const materials=data.value("materials",std::string{"basic"});
        if(materials!="basic" && materials!="terrain") return false;
        terrain=materials=="terrain";
        operatorsOnly=data.value("operatorsOnly",true);
        dimensionId=data.value("dimension",0);
        if(dimensionId<0 || dimensionId>2) return false;
        if(!data.at("min").is_array() || !data.at("max").is_array() ||
           data.at("min").size()!=3 || data.at("max").size()!=3) return false;
        for(auto key:{"min","max"}) for(auto const& coord:data.at(key))
            if(!coord.is_number_integer() || coord.get<double>() < -30000000. || coord.get<double>() > 30000000.) return false;
        area.lo=data.at("min").get<Pos>();
        area.hi=data.at("max").get<Pos>();
        if(!area.contains(area.lo)) return false;
        settings.speed=data.value("collapseSpeed",10u);
        settings.maxObjects=data.value("maxCollapseObjects",100u);
        settings.dropBlocks=data.value("dropBlocks",true);
        settings.limit=Limit::JavaGroup;
        if(settings.speed>1200 || settings.maxObjects>10000) return false;
    } catch(std::exception const& error) {
        mod.getLogger().error("Invalid collapse settings {}",error.what());
        return false;
    }
    auto& bus=ll::event::EventBus::getInstance();
    tick=bus.emplaceListener<ll::event::ServerLevelTickEvent>(step);
    stop=bus.emplaceListener<ll::event::ServerStoppingEvent>([](auto&){queue.clear();});
    if(tick && stop) hooked=Broken::hook()>=0;
    if(!hooked) {disable();return false;}
    active=true;
    mod.getLogger().info("Bounded collapse enabled, delay {} limit {} drops {}",
                         settings.speed,settings.maxObjects,settings.dropBlocks);
    return true;
}
}
