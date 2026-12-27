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
#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include <chrono>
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
ll::event::ListenerPtr click;
std::atomic_bool mouseHeld{},mousePressed{},interactive{};
uint64_t clicks{},liveFrames{};
double solveTotal{},drawTotal{},maxFrame{};
using Clock=std::chrono::steady_clock;
double elapsedMs(Clock::time_point a,Clock::time_point b) {
    return std::chrono::duration<double,std::milli>(b-a).count();
}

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
    if(!click && cfg.quickUseMouseButton) {
        click=ll::event::EventBus::getInstance().emplaceListener<ll::event::MouseInputEvent>(
            [button=cfg.quickUseMouseButton](ll::event::MouseInputEvent& event) {
                if(event.actionButtonId()!=button) return;
                if(!event.buttonData()) {mouseHeld=false;return;}
                if(!event.isCancelled() && interactive && !mouseHeld.exchange(true)) mousePressed=true;
            });
    }
    if(!placedHook) placedHook=UseBlock::hook()>=0;
    if(!airHook) airHook=UseAir::hook()>=0;
    return placedHook && airHook && (!cfg.quickUseMouseButton || click);
}
void reset() {
    requested=0;
    interactive=mousePressed=mouseHeld=false;
    if(sim) sim->clear();
    if(actions || generated)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid actions {} generated {} drawn {} retired {} contacts {} cues {}",
            actions,generated,drawn,retired,contacts,sounds);
    if(actions || hookUses)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid use ticks {} interact ticks {} surface markers {}",hookUses,heldTicks,markers);
    if(liveFrames) ll::mod::NativeMod::current()->getLogger().info(
        "Liquid clicks {} live ticks {} solver {:.2f} ms draw {:.2f} ms max {:.2f} ms",clicks,liveFrames,
        solveTotal/liveFrames,drawTotal/liveFrames,maxFrame);
    clicks=liveFrames=0;
    solveTotal=drawTotal=maxFrame=0;
    markers=hookUses=heldTicks=0;
    actions=generated=drawn=retired=contacts=sounds=0;
    wasOpen=false;
}
bool stop() {
    if(click && !ll::event::EventBus::getInstance().removeListener(click)) return false;
    click.reset();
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
    if(!player || &player->getLevel()!=&level) {
        interactive=mousePressed=mouseHeld=false;
        return;
    }
    bool const open=!client->isInGameInputEnabled() || player->isSpectator();
    auto* input=client->getInput();
    interactive=!open && player->isSneaking();
    if(!interactive) mouseHeld=false;
    bool const press=mousePressed.exchange(false);
    clicks+=press;
    bool const held=mouseHeld || (input && input->mInteractActive);
    heldTicks+=held;
    hookUses+=pending==reinterpret_cast<uintptr_t>(player);
    bool const use=press || held || pending==reinterpret_cast<uintptr_t>(player);
    Sink sink{scene,ripples};
    auto const start=Clock::now();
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
        auto const solved=Clock::now();
        auto stats=surface.draw(*player,*sim,shading && int(player->getDimensionId())==0,{1024,32.f,baseRadius});
        if(stats.ready) markers+=stats.sent;
        else draw(level,*player,*sim);
        auto const end=Clock::now();
        ++liveFrames;
        solveTotal+=elapsedMs(start,solved);
        drawTotal+=elapsedMs(solved,end);
        maxFrame=std::max(maxFrame,elapsedMs(start,end));
    }
}
}
