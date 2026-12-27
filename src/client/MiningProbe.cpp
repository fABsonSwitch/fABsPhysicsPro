#include "client/MiningProbe.h"
#include "MiningWindows.h"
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
};
struct Session {
    uint64_t id{};
    uintptr_t level{},dimension{};
    std::array<Counts,Groups> stats{};
    std::atomic_uint64_t overflow{},unbalanced{};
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

// Only the typed destruction-texture query is instrumented. Preserve the
// engine's return value, RNG consumption and all particle submissions.
LL_STATIC_HOOK(DestructionUv,ll::memory::HookPriority::Normal,&LevelRendererPlayer::getDestructionParticlesTexture,
               ::TextureUVCoordinateSet,::IRandom& random,::Block const& block) {
    Guard guard;
    if(auto session=active.load()) {
        auto current=windows.top(session->id);
        auto& row=session->stats[current?current->group:Outside];
        ++row.uv;
        if(current && !current->withUv) {
            current->withUv=true;
            ++row.withUv;
        }
    }
    return origin(random,block);
}
}

void start(std::filesystem::path const& directory) {
    if(installed)return;
    std::error_code ec;
    if(!std::filesystem::is_regular_file(directory/"mining-probe.enabled",ec))return;
    installed=DestructionUv::hook()>=0;
    ll::mod::NativeMod::current()->getLogger().info("Mining probe destruction UV hook {}",installed);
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
    }
    log.info("Mining probe overflow {} unbalanced {}",session->overflow.load(),session->unbalanced.load());
}
void observe(::Level& level,::Dimension& dimension) {
    if(!installed)return;
    auto const l=reinterpret_cast<uintptr_t>(&level),d=reinterpret_cast<uintptr_t>(&dimension);
    if(auto previous=active.load();previous && previous->level==l && previous->dimension==d)return;
    leave();
    if(!level.isClientSide())return;
    auto session=std::make_shared<Session>();
    session->id=++serial;session->level=l;session->dimension=d;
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
