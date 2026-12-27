#include "client/MiningProbe.h"
#include "MiningWindows.h"
#include "BlockDebrisMining.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/client/renderer/texture/TextureUVCoordinateSet.h"
#include "mc/deps/core/math/IRandom.h"
#include "mc/deps/core/utility/UniqueOwnerPointer.h"
#include "mc/world/ParticleProvider.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/LevelEventManager.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include <atomic>
#include <memory>

namespace physics_pro::debris::mining::probe {
namespace {
using Event=SharedTypes::Legacy::LevelEvent;
using Subscription=Bedrock::PubSub::Subscription;
using Position=Bedrock::PubSub::ConnectPosition;
struct Counts {
    std::atomic_uint64_t events{},withUv{},uv{},terrain{},sameCell{};
    std::atomic_uint64_t eligible{},suppressed{},misses{};
};
struct Session {
    uint64_t id{};
    uintptr_t level{},dimension{};
    std::array<Counts,Groups> stats{};
    std::atomic_uint64_t overflow{},unbalanced{};
    std::atomic_bool running{};
    std::atomic<std::shared_ptr<RuleBook const>> rules{};
    void refresh(std::shared_ptr<RuleBook const> const& book,bool enabled) {
        rules.store(book);
        running.store(enabled);
    }
};
std::atomic<std::shared_ptr<Session>> active{};
std::unique_ptr<Subscription> begin,end,terrain;
thread_local Windows windows;
uint64_t serial{};
std::atomic_uint inFlight{};
bool installed{};
struct Guard {
    Guard(){++inFlight;}
    ~Guard(){--inFlight;}
};
Group classify(Event event) {
    switch(event) {
    case Event::ParticlesCrackBlockDown:
    case Event::ParticlesCrackBlockUp:
    case Event::ParticlesCrackBlockNorth:
    case Event::ParticlesCrackBlockSouth:
    case Event::ParticlesCrackBlockWest:
    case Event::ParticlesCrackBlockEast:return Directed;
    case Event::ParticlesCrackBlock:return Generic;
    case Event::ParticlesDestroyBlock:return Destroy;
    case Event::ParticlesDestroyBlockNoSound:return Silent;
    default:return Outside;
    }
}

// Keep the RNG draw and return a private copy. Never modify the shared atlas or event.
LL_STATIC_HOOK(DestructionUv,ll::memory::HookPriority::Normal,&LevelRendererPlayer::getDestructionParticlesTexture,
               ::TextureUVCoordinateSet,::IRandom& random,::Block const& block) {
    Guard guard;
    auto result=origin(random,block);
    if(auto session=active.load()) {
        auto current=windows.top(session->id);
        auto& row=session->stats[current?current->group:Outside];
        ++row.uv;
        if(current) {
            if(!current->withUv) ++row.withUv;
            bool eligible=false;
            if(current->destroy() && !current->withUv) {
                try {
                    auto rules=session->rules.load();
                    eligible=rules && rules->settings.enabled && rules->settings.maxObjects && !block.isAir() &&
                             suppressBreak(*rules,block.getTypeName(),false);
                } catch(...) {}
            }
            if(eligible) {
                ++row.eligible;
                if(session->running.load() && !session->unbalanced.load() && session==active.load()) {
                    try {
                        auto tile=BlockGraphics::getTextureUVCoordinateSet("fabsphysicspro_mining_clear",0,0);
                        auto const& path=tile.sourceFileLocation->mPath->value;
                        if(clearTile(path,tile._u0,tile._v0,tile._u1,tile._v1,tile._texSizeW,tile._texSizeH)) {
                            result=tile;
                            ++row.suppressed;
                        } else if(++row.misses==1) {
                            ll::mod::NativeMod::current()->getLogger().warn(
                                "Mining tile unavailable: {} {}x{} source {}x{}",path,tile._texSizeW,
                                tile._texSizeH,tile._sourceImageWidth,tile._sourceImageHeight);
                        }
                    } catch(...) {++row.misses;}
                }
            }
            current->withUv=true;
        }
    }
    return result;
}
}

void start() {
    if(installed)return;
    installed=DestructionUv::hook()>=0;
    if(!installed) ll::mod::NativeMod::current()->getLogger().warn("Using original block particles");
}
void leave() {
    auto session=active.exchange({});
    auto detach=[](auto& sub){if(sub){sub->disconnect();sub.reset();}};
    detach(begin);detach(end);detach(terrain);
    if(!session)return;
    auto& log=ll::mod::NativeMod::current()->getLogger();
    constexpr char const* label[]={"other","directed","generic","destroy","silent"};
    for(size_t i=0;i<Groups;++i) {
        auto const& row=session->stats[i];
        log.info("Mining probe {} events {} withUV {} UV {} terrain {} sameCell {}",
            label[i],row.events.load(),row.withUv.load(),row.uv.load(),row.terrain.load(),row.sameCell.load());
        log.info("Mining atlas {} eligible {} masked {} missing {}",label[i],row.eligible.load(),
                 row.suppressed.load(),row.misses.load());
    }
    log.info("Mining probe overflow {} unbalanced {}",session->overflow.load(),session->unbalanced.load());
}
void observe(::Level& level,::Dimension& dimension,std::shared_ptr<RuleBook const> const& rules,bool enabled) {
    if(!installed)return;
    auto const l=reinterpret_cast<uintptr_t>(&level),d=reinterpret_cast<uintptr_t>(&dimension);
    if(auto previous=active.load();previous && previous->level==l && previous->dimension==d) {
        previous->refresh(rules,enabled);
        return;
    }
    leave();
    if(!level.isClientSide())return;
    auto session=std::make_shared<Session>();
    session->id=++serial;session->level=l;session->dimension=d;
    session->refresh(rules,enabled);
    auto manager=level.getLevelEventManager();
    auto& events=manager->getLevelEventDataConnector();
    begin.reset(new Subscription(events.connect([session](Event event,Vec3 const& p,int){
        Guard guard;
        if(session!=active.load())return;
        auto const group=classify(event);
        ++session->stats[group].events;
        if(!windows.enter(session->id,{int(event),group,p.x,p.y,p.z}))++session->overflow;
    },Position::AtFront,nullptr)));
    end.reset(new Subscription(events.connect([session](Event event,Vec3 const&,int){
        Guard guard;
        if(session==active.load() && !windows.exit(session->id,int(event)))++session->unbalanced;
    },Position::AtBack,nullptr)));
    Bedrock::PubSub::Connector<ParticleProvider::AddTerrainParticleFunction>& publisher=
        level.mParticleProvider.get()->mAddTerrainParticleEffectPublisher.get();
    terrain.reset(new Subscription(publisher.connect([session](
        BlockPos const& p,Block const&,Vec3 const&,float,float,float){
        Guard guard;
        if(session!=active.load())return;
        auto current=windows.top(session->id);
        auto& row=session->stats[current?current->group:Outside];
        ++row.terrain;
        if(current && current->matches(p.x,p.y,p.z))++row.sameCell;
    },Position::AtBack,nullptr)));
    active.store(session);
}
bool stop() {
    leave();
    if(installed && !DestructionUv::unhook())return false;
    installed=false;
    return inFlight.load()==0;
}
}
