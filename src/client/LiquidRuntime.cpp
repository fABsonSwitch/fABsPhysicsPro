#include "client/LiquidRuntime.h"
#include "client/ClientLiquidRender.h"
#include "LiquidSinkRipples.h"
#include "WeatherScene.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/input/ClientInputHandler.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/world/gamemode/GameMode.h"
#include <atomic>

namespace physics_pro::liquid {
namespace {
std::unique_ptr<ClientSimulation> sim;
std::atomic<uintptr_t> requested{};
bool placedHook{},airHook{};
uint64_t generated{},drawn{},sounds{},contacts{},retired{},actions{};
float volume{},baseRadius{};
ClientLiquidRender surface;
uint64_t markers{},hookUses{},heldTicks{};
bool wasOpen{};

void markUse(Player& player) {
    if(!player.isSneaking() || player.isSpectator()) return;
    auto client=ll::service::getClientInstance();
    if(client && client->getLocalPlayer()==&player && client->isInGameInputEnabled())
        requested.store(reinterpret_cast<uintptr_t>(&player));
}
LL_TYPE_INSTANCE_HOOK(UseBlock,ll::memory::HookPriority::Normal,GameMode,&GameMode::$startBuildBlock,
                      void,BlockPos const& pos,uchar face,HandSlot hand) {
    markUse(mPlayer);
    origin(pos,face,hand);
}
LL_TYPE_INSTANCE_HOOK(UseAir,ll::memory::HookPriority::Normal,GameMode,&GameMode::$useItem,
                      bool,ItemStack& item,HandSlot hand) {
    markUse(mPlayer);
    return origin(item,hand);
}

struct Sink {
    WeatherScene& scene;
    bool enabled;
    SinkRipples impulses{};
    void operator()(Contact hit,Vector p) {if(enabled) impulses(hit,p);}
    void finishStep() {
        impulses.drain([](Vector p){return std::optional<int>{int(std::floor(p.y))};},
                       [&](FppRippleV1 const& e){scene.addImpulse(e);});
    }
};

void draw(Level& level,LocalPlayer& player,ClientSimulation& active) {
    auto client=ll::service::getClientInstance();
    static HashedString const id("fabsphysicspro:liquid_drop");
    if(!client || !client->getMinecraftGame_DEPRECATED().getParticleEffectGroup().getParticleEffectInfo(id))
        return;
    auto& vars=*player.mMolangVariables;
    auto set=[&](char const* name,float v){vars.setMolangVariable(HashedString(name),::MolangScriptArg(v));};
    auto eye=player.getEyePos();
    active.positions([&](Instance const& sample) {
        auto const& p=sample.position;
        if(!(sample.radius>0) || std::abs(eye.x-p.x)>64 || std::abs(eye.y-p.y)>64 || std::abs(eye.z-p.z)>64) return;
        auto const a=sample.previous;
        set("variable.fpp_lr",sample.radius);
        set("variable.fpp_lx",float(20*(p.x-a.x)));
        set("variable.fpp_ly",float(20*(p.y-a.y)));
        set("variable.fpp_lz",float(20*(p.z-a.z)));
        level.addParticleEffect(id,Vec3{float(a.x),float(a.y),float(a.z)},vars);
        ++drawn;
    });
}
}

bool start(Settings const& cfg) {
    sim.reset();
    if(!cfg.liquidPhysics) return true;
    baseRadius=cfg.liquidComputeParticleSize;
    auto config=clientDefaults();
    config.amount=cfg.liquidComputeAmount;
    config.capacity=cfg.cpuParticleBudget;
    config.radius=cfg.liquidComputeParticleSize;
    config.viscosity=cfg.liquidComputeViscosity;
    config.friction=cfg.liquidComputeFriction;
    config.lifetime=cfg.particleLifetimeLiquids;
    config.variance=cfg.particleLifetimeVarianceLiquids;
    config.shrink=cfg.liquidComputeShrinkTime;
    volume=cfg.liquidComputeSoundVolume;
    sim=std::make_unique<ClientSimulation>(config);
    if(!placedHook) placedHook=UseBlock::hook()>=0;
    if(!airHook) airHook=UseAir::hook()>=0;
    return placedHook && airHook;
}
void reset() {
    requested=0;
    if(sim) sim->clear();
    if(actions || generated)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid actions {} generated {} drawn {} retired {} contacts {} cues {}",
            actions,generated,drawn,retired,contacts,sounds);
    if(actions || hookUses)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid use ticks {} interact ticks {} surface markers {}",hookUses,heldTicks,markers);
    markers=hookUses=heldTicks=0;
    actions=generated=drawn=retired=contacts=sounds=0;
    wasOpen=false;
}
bool stop() {
    if(placedHook && !UseBlock::unhook()) return false;
    placedHook=false;
    if(airHook && !UseAir::unhook()) return false;
    airHook=false;
    return true;
}
void update(Level& level,WeatherScene& scene,bool ripples,bool shading) {
    if(!sim) return;
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    auto const pending=requested.exchange(0);
    if(!player || &player->getLevel()!=&level) return;
    bool const open=!client->isInGameInputEnabled() || player->isSpectator();
    auto* input=client->getInput();
    bool const held=input && input->mInteractActive;
    heldTicks+=held;
    hookUses+=pending==reinterpret_cast<uintptr_t>(player);
    bool const use=held || pending==reinterpret_cast<uintptr_t>(player);
    Sink sink{scene,ripples};
    auto const result=sim->tick(*player,use,open || (held && wasOpen),volume,sink);
    wasOpen=open;
    if(result.toggle!=Change::None) {
        ++actions;
        ll::mod::NativeMod::current()->getLogger().info("Active liquid sources {}",result.sources);
    }
    contacts+=result.water+result.magma;
    sounds+=result.sounds;
    retired+=result.retired;
    generated+=result.generated;
    if(result.live) {
        auto stats=surface.draw(*player,*sim,shading && int(player->getDimensionId())==0,{1024,32.f,baseRadius});
        if(stats.ready) markers+=stats.sent;
        else draw(level,*player,*sim);
    }
}
}
