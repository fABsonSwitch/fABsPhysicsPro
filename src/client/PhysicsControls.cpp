#include "client/PhysicsControls.h"
#include "PhysicsControlSettings.h"
#include "PhysicsMenuApi.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/KeyInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/CaretMeasureData.h"
#include "mc/client/gui/GuiData.h"
#include "mc/client/gui/TextMeasureData.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/input/RectangleArea.h"
#include "mc/world/level/Level.h"
#include <atomic>
#include <cstdio>
#include <mutex>
#include <optional>
#include <windows.h>

namespace physics_pro::controls {
namespace {
struct FullApi {
    menu::Api base;
    int (*openMenu)(char const*,int);
    int (*closeMenu)();
    int (*isMenuOpen)();
};
FullApi const* lookup() {
    auto lib=GetModuleHandleW(L"ModMenuBE.dll");
    using Query=FullApi const*(*)(uint32_t);
    auto query=lib?reinterpret_cast<Query>(GetProcAddress(lib,"ModMenu_GetApi")):nullptr;
    auto api=query?query(1):nullptr;
    return api && api->base.version>=1 && api->base.structSize>=sizeof(FullApi) &&
           api->openMenu && api->isMenuOpen ? api : nullptr;
}

ll::event::ListenerPtr inputListener,hudListener;
std::mutex inputMutex,displayMutex;
std::atomic_bool debug{},ready{},hasBlocks{},hasKeys{},hasHud{};
std::atomic_int rebind{-1};
Shortcuts shortcuts;
Average average;
std::optional<Sample> latest;

void draw(ll::event::AfterUIRenderEvent& event) {
    if(!debug.load() || event.isCancelled()) return;
    auto screen=event.screenView().getScreenName();
    if(screen!="hud_screen" && screen!="hud.hud_screen") return;
    auto& client=event.uiRenderContext().mClient;
    if(!client.isInGameInputEnabled() || client.getOptions().getHideHud()) return;
    auto main=ll::service::getClientInstance();
    if(!main || main->getLocalPlayer()!=client.getLocalPlayer() || !client.getLocalPlayer()) return;
    auto gui=client.getGuiData();
    if(!gui->mScreenSizeDataValid) return;
    auto size=*gui->mScreenSizeData->clientUIScreenSize;
    if(!(size.x>=178.f && size.y>=92.f)) return;
    Sample data;
    {
        std::lock_guard lock(displayMutex);
        if(!latest) return;
        data=*latest;
    }
    ::UIRenderContext& ui=event.uiRenderContext();
    constexpr auto align=::ui::TextAlignment::Left;
    float y=size.y-86.f;
    ::RectangleArea panel{3.f,174.f,y-2.f,y+42.f};
    ui.fillRectangle(panel,::mce::Color(.02f,.04f,.07f,1.f),.72f);
    auto line=[&](char const* label){
        ::RectangleArea rect{6.f,173.f,y,y+10.f};
        ui.drawDebugText(rect,std::string(label),::mce::Color(.9f,.96f,1.f,1.f),1.f,align,
            ::TextMeasureData{.85f,0.f,false,false,false,align},::CaretMeasureData{-1,false});
        y+=10.f;
    };
    char text[128];
    std::snprintf(text,sizeof(text),"Physics Pro  |  CPU tick %.2f ms",data.total);line(text);
    std::snprintf(text,sizeof(text),"Weather %.2f   Debris %.2f ms",data.ms[Weather],data.ms[Debris]);line(text);
    std::snprintf(text,sizeof(text),"Liquid %.2f   Smoke %.2f ms",data.ms[Liquid],data.ms[Smoke]);line(text);
    std::snprintf(text,sizeof(text),"Bodies %zu   Weather %zu%s",data.bodies,data.weather,data.grabbing?"   Grab":"");line(text);
    ui.flushText(0.f,std::nullopt);
}
}

bool keysAvailable(){return hasKeys.load();}
bool grabAvailable(){return hasBlocks.load();}
bool hudAvailable(){return hasHud.load();}
bool menuAvailable(){return lookup()!=nullptr;}
void menuReady(bool state){ready=state;}
bool debugEnabled(){return debug.load();}
void setDebug(bool state){
    std::lock_guard lock(displayMutex);
    debug=state && hasHud.load();
    latest.reset();
    average={};
}
Tick::~Tick() {
    if(!active) return;
    sample.total=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    std::lock_guard lock(displayMutex);
    if(!debug.load()) return;
    auto current=average.add(sample);
    if(!latest || !average.count) latest=current;
}

void apply(Keys const& keys) {
    if(!keys.valid()) return;
    std::lock_guard lock(inputMutex);
    if(keys.code[Grab]!=shortcuts.keys.code[Grab] && grabAvailable()) rebind=keys.code[Grab];
    shortcuts.bind(keys);
}
int takeGrab(){return rebind.exchange(-1);}
bool poll(::Level& level) {
    auto client=ll::service::getClientInstance();
    auto* local=client?client->getLocalPlayer():nullptr;
    auto api=ready.load()?lookup():nullptr;
    bool const gameplay=local && &local->getLevel()==&level && client->isInGameInputEnabled() &&
                        (!api || !api->isMenuOpen());
    Shortcuts::Press press;
    {
        std::lock_guard lock(inputMutex);
        press=shortcuts.poll(gameplay);
    }
    if(press.debug) setDebug(!debugEnabled());
    if(press.menu && api && api->openMenu(menu::modId,1)) return false;
    return gameplay;
}
void reset() {
    {
        std::lock_guard lock(inputMutex);
        shortcuts.poll(false);
        shortcuts.held={};
    }
    std::lock_guard lock(displayMutex);
    latest.reset();
    average={};
}
void start(std::filesystem::path const& directory,int grab,bool blocks) {
    Profile settings;
    settings.open(directory,grab,[](std::string_view file,char const* why){
        ll::mod::NativeMod::current()->getLogger().warn("Skipped physics shortcuts in {} ({})",file,why);
    });
    hasBlocks=blocks;
    {
        std::lock_guard lock(inputMutex);
        shortcuts.bind(settings.resolved());
        rebind=-1;
    }
    auto& bus=ll::event::EventBus::getInstance();
    if(!inputListener) inputListener=bus.emplaceListener<ll::event::KeyInputEvent>(
        [](ll::event::KeyInputEvent& e){
            std::lock_guard lock(inputMutex);
            shortcuts.event(e.keyCode(),e.isDown(),e.isCancelled());
        },ll::event::EventPriority::Lowest);
    if(!hudListener) hudListener=bus.emplaceListener<ll::event::AfterUIRenderEvent>(draw);
    hasKeys=inputListener!=nullptr;
    hasHud=hudListener!=nullptr;
    if(!hasKeys || !hasHud) ll::mod::NativeMod::current()->getLogger().warn(
        "Physics shortcuts available {}, debug HUD available {}",keysAvailable(),hudAvailable());
}
bool stop() {
    hasBlocks=hasKeys=hasHud=ready=false;
    setDebug(false);
    auto& bus=ll::event::EventBus::getInstance();
    if(inputListener && !bus.removeListener(inputListener)) return false;
    inputListener.reset();
    if(hudListener && !bus.removeListener(hudListener)) return false;
    hudListener.reset();
    reset();
    return true;
}
}
