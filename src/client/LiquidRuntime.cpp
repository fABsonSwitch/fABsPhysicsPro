#include "client/ClientPhysics.h"
#include "client/LiquidRuntime.h"
#include "client/LiquidClient.h"
#include "BlockDebrisRules.h"
#include "client/ClientLiquidRender.h"
#include "LiquidSinkRipples.h"
#include "WeatherScene.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/input/ClientInputHandler.h"
#include "mc/deps/input/MouseAction.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/world/gamemode/InteractionResult.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include <chrono>

namespace physics_pro::liquid {
namespace {
std::unique_ptr<ClientSimulation> sim;
bool placedHook{},airHook{},itemOnHook{};
uint64_t capturedTargets{},ambiguousTargets{};
uint64_t generated{},drawn{},sounds{},contacts{},retired{},actions{};
float volume{};
ClientLiquidRender surface;
uint64_t markers{},hookUses{},heldTicks{};
ll::event::ListenerPtr click;
ClientUse useInput;
static_assert(MouseAction::ActionRight==2 && MouseAction::DataUp==0 && MouseAction::DataDown==1);
uint64_t clicks{},liveFrames{};
uint64_t crouched{},withStick{},duplicates{},cancelled{},overflow{};
double solveTotal{},drawTotal{},maxFrame{};
using Clock=std::chrono::steady_clock;
double elapsedMs(Clock::time_point a,Clock::time_point b) {
    return std::chrono::duration<double,std::milli>(b-a).count();
}

void markUse(Player& player,ClientUse::Path path,std::optional<Hit> hit={}) {
    if(controls::paused() || !player.isSneaking() || player.isSpectator()) return;
    auto client=ll::service::getClientInstance();
    auto* local=client?client->getLocalPlayer():nullptr;
    if(local && local==&player && client->isInGameInputEnabled() && ClientSimulation::holdsStick(*local))
        useInput.request(reinterpret_cast<uintptr_t>(local),reinterpret_cast<uintptr_t>(&local->getDimension()),path,hit);
}
LL_TYPE_INSTANCE_HOOK(UseBlock,ll::memory::HookPriority::Normal,GameMode,&GameMode::$startBuildBlock,
                      void,BlockPos const& pos,uchar face,HandSlot hand) {
    markUse(mPlayer,ClientUse::Path::Build,blockTarget({pos.x,pos.y,pos.z},face));
    origin(pos,face,hand);
}
LL_TYPE_INSTANCE_HOOK(UseItemOn,ll::memory::HookPriority::Normal,GameMode,&GameMode::$useItemOn,
                      ::InteractionResult,ItemStack& item,BlockPos const& pos,uchar face,
                      Vec3 const& hit,HandSlot hand,Block const* block,bool first) {
    if(first) markUse(mPlayer,ClientUse::Path::ItemOn,blockTarget({pos.x,pos.y,pos.z},face));
    return origin(item,pos,face,hit,hand,block,first);
}
LL_TYPE_INSTANCE_HOOK(UseAir,ll::memory::HookPriority::Normal,GameMode,&GameMode::$useItem,
                      bool,ItemStack& item,HandSlot hand) {
    markUse(mPlayer,ClientUse::Path::Air);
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
    EffectVariables variables;
    auto& vars=variables.forPlayer(player);
    static HashedString const radius("variable.fpp_lr"),dx("variable.fpp_lx"),dy("variable.fpp_ly"),
                              dz("variable.fpp_lz");
    RadiusWrites<float> size;
    auto set=[&](HashedString const& name,float v){vars.setMolangVariable(name,::MolangScriptArg(v));};
    auto eye=player.getEyePos();
    active.positions([&](Instance const& sample) {
        auto const& p=sample.position;
        if(!(sample.radius>0) || std::abs(eye.x-p.x)>64 || std::abs(eye.y-p.y)>64 || std::abs(eye.z-p.z)>64) return;
        auto const a=sample.previous;
        if(size.changed(sample.radius)) set(radius,sample.radius);
        set(dx,float(20*(p.x-a.x)));
        set(dy,float(20*(p.y-a.y)));
        set(dz,float(20*(p.z-a.z)));
        level.addParticleEffect(id,Vec3{float(a.x),float(a.y),float(a.z)},vars);
        ++drawn;
    });
}
}

void setVolume(float value){volume=value;}
bool start(Settings const& cfg) {
    sim.reset();
    useInput.clear();
    if(!cfg.liquidPhysics) return true;
    volume=cfg.liquidComputeSoundVolume;
    sim=std::make_unique<ClientSimulation>(clientConfig(cfg));
    bool const capture=useMouseButton(cfg.quickUseMouseButton);
    if(!click && capture) {
        click=ll::event::EventBus::getInstance().emplaceListener<ll::event::MouseInputEvent>(
            [button=cfg.quickUseMouseButton](ll::event::MouseInputEvent& event) {
                if(controls::paused() || event.actionButtonId()!=button) return;
                useInput.event(event.buttonData(),event.isCancelled());
            },ll::event::EventPriority::Lowest);
    }
    if(!placedHook) placedHook=UseBlock::hook()>=0;
    if(!airHook) airHook=UseAir::hook()>=0;
    if(!itemOnHook) itemOnHook=UseItemOn::hook()>=0;
    return placedHook && airHook && (!capture || click);
}
void reset() {
    useInput.clear();
    if(sim && generated) {
        auto const& audio=sim->flowAudio();
        auto const& count=audio.flow.stats;
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid audio nearby {} delayed {} out of range {} moved away {} started {}",
            count.close,count.delayed,count.outOfRange,count.movedAway,audio.started);
    }
    if(sim) sim->clear();
    if(actions || generated)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid actions {} generated {} drawn {} retired {} fluid contacts {} cues {}",
            actions,generated,drawn,retired,contacts,sounds);
    if(actions || hookUses)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid use ticks {} interact ticks {} surface markers {}",hookUses,heldTicks,markers);
    if(liveFrames) ll::mod::NativeMod::current()->getLogger().info(
        "Liquid clicks {} live ticks {} solver {:.2f} ms draw {:.2f} ms max {:.2f} ms",clicks,liveFrames,
        solveTotal/liveFrames,drawTotal/liveFrames,maxFrame);
    if(clicks || duplicates || cancelled || overflow || hookUses)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid input edges {} crouched {} stick {} repeated {} cancelled {} overflow {} native {} held {}",
            clicks,crouched,withStick,duplicates,cancelled,overflow,hookUses,heldTicks);
    if(capturedTargets || ambiguousTargets || hookUses)
        ll::mod::NativeMod::current()->getLogger().info(
            "Liquid captured targets {} ambiguous ticks {} itemOn hook {}",capturedTargets,ambiguousTargets,itemOnHook);
    capturedTargets=ambiguousTargets=0;
    clicks=liveFrames=0;
    solveTotal=drawTotal=maxFrame=0;
    markers=hookUses=heldTicks=0;
    actions=generated=drawn=retired=contacts=sounds=0;
    crouched=withStick=duplicates=cancelled=overflow=0;
}
bool stop() {
    useInput.clear();
    if(itemOnHook && !UseItemOn::unhook()) return false;
    itemOnHook=false;
    if(click && !ll::event::EventBus::getInstance().removeListener(click)) return false;
    click.reset();
    if(placedHook && !UseBlock::unhook()) return false;
    placedHook=false;
    if(airHook && !UseAir::unhook()) return false;
    airHook=false;
    return true;
}
void update(Level& level,WeatherScene& scene,bool ripples,bool shading,debris::RuleBook const* rules,int cpuThreads) {
    if(!sim) return;
    sim->setThreads(cpuThreads);
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    if(!player || &player->getLevel()!=&level) {
        useInput.clear();
        return;
    }
    bool const open=!client->isInGameInputEnabled() || player->isSpectator();
    auto* input=client->getInput();
    auto const owner=reinterpret_cast<uintptr_t>(player);
    auto const frame=useInput.sample(owner,reinterpret_cast<uintptr_t>(&player->getDimension()),!open,
                                     input && input->mInteractActive);
    auto const& use=frame.use;
    capturedTargets+=frame.count;
    ambiguousTargets+=frame.ambiguous;
    clicks+=use.presses;
    heldTicks+=use.held && !use.blocked;
    hookUses+=frame.native;
    duplicates+=use.duplicates;
    cancelled+=use.cancelled;
    overflow+=use.overflow;
    Sink sink{scene,ripples};
    auto const start=Clock::now();
    sim->setGravity(worldGravity(rules,int(player->getDimensionId())));
    auto const result=sim->tick(*player,frame,volume,sink);
    if(result.crouching) crouched+=use.presses;
    if(result.hasStick) withStick+=use.presses;
    if(result.toggle!=Change::None) {
        actions+=result.changes;
        ll::mod::NativeMod::current()->getLogger().info("Active liquid sources {}",result.sources);
    }
    contacts+=result.water+result.magma;
    sounds+=result.sounds;
    retired+=result.retired;
    generated+=result.generated;
    if(result.live) {
        auto const solved=Clock::now();
        auto stats=surface.draw(*player,*sim,shading && int(player->getDimensionId())==0,{2048,32.f,sim->baseRadius(),true});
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
