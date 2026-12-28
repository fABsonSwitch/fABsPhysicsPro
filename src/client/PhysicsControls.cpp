#include "client/PhysicsControls.h"
#include "client/ClientPhysics.h"
#include "GuiPhysics.h"
#include "mc/client/gui/controls/UIControl.h"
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

ll::event::ListenerPtr inputListener,hudListener,guiListener;
std::atomic_bool hasGui{},guiEnabled{};
using Clock=std::chrono::steady_clock;
std::atomic<Clock::duration::rep> toggleRequest{};
struct Button {
    std::weak_ptr<UIControl> control;
    glm::vec2 origin,applied;
    bool move(UIControl& c,glm::vec2 target) {
        auto& pos=c.mParentRelativePosition.get();
        if(pos==target) return false;
        pos=target;
        c._setPositionDirty();
        applied=target;
        return true;
    }
};
struct PauseLayer {
    gui::Screen sim;
    std::vector<Button> buttons;
    Clock::time_point last{};
    glm::vec2 extent{};
    ScreenView* owner{};
    void clear() {
        for(auto& button:buttons) {
            if(auto c=button.control.lock(); c && c->mParentRelativePosition.get()==button.applied)
                button.move(*c,button.origin);
        }
        owner=nullptr;
        buttons.clear();
        sim.close();
    }
    static void refreshHover(ScreenView& view) {
        if(view.mInputMode!=InputMode::Mouse || !view.mHasFocus) return;
        // Bedrock normally recomputes hover only on mouse motion. Re-evaluate
        // the last point after moving all rows, without generating a click.
        auto const point=view.mPointerLocationPrevious.get();
        if(std::isfinite(point.x) && std::isfinite(point.y) && point.x>=0 && point.y>=0)
            view._handlePointerLocation(point,FocusImpact::Neutral,true,false);
    }
    void begin(ScreenView& view,Clock::time_point now) {
        std::vector<gui::Widget> widgets;
        extent=view.mSize.get();
        owner=&view;
        last=now;
        for(auto const& input:view.mInputControls.get()) {
            if(!input) continue;
            // The input can be an unnamed child inside a named button. Move the
            // entire panel entry, including all hover states and the input.
            auto control=input;
            bool row=false;
            for(unsigned depth=0;depth<12;++depth) {
                auto parent=control->mParent.lock();
                if(!parent) break;
                if(parent->mName.get()=="button_panel") {row=true;break;}
                control=parent;
            }
            if(!row) continue;
            auto& c=*control;
            if(c.mCachedPositionDirty) c._setCachedPosition();
            auto const p=c.mCachedPosition.get(),size=c.mSize.get();
            if(p.x<0 || p.y<0 || size.x<4 || size.y<4 || p.x+size.x>extent.x ||
               p.y+size.y>extent.y || size.x>extent.x*.9f || size.y>extent.y*.25f) continue;
            auto const id=reinterpret_cast<uintptr_t>(&c);
            if(std::any_of(widgets.begin(),widgets.end(),[&](auto const& w){return w.id==id;})) continue;
            auto const start=c.mParentRelativePosition.get();
            widgets.push_back({id,{p.x,p.y},{size.x,size.y}});
            buttons.push_back({control,start,start});
            if(buttons.size()==gui::Screen::maxWidgets) break;
        }
        auto& log=ll::mod::NativeMod::current()->getLogger();
        log.info("Pause physics: {} buttons, {} inputs, {} x {}",buttons.size(),
                 view.mInputControls->size(),extent.x,extent.y);
        if(!sim.open({extent.x,extent.y},widgets,false,false)) {
            clear();
            guiEnabled=false;
            return;
        }
        sim.enable(true);
    }
    void frame(ScreenView& view,Clock::time_point now) {
        if(owner && (owner!=&view || extent!=view.mSize.get())) {
            clear();
            guiEnabled=false;
            return;
        }
        if(!owner && guiEnabled) begin(view,now);
        if(!owner) return;
        sim.enable(guiEnabled.load());
        sim.advance(std::chrono::duration<double>(now-last).count());
        last=now;
        if(sim.mode()==gui::State::Off) {clear();refreshHover(view);return;}
        bool moved=false;
        for(size_t i=0;i<buttons.size();++i) {
            auto& b=buttons[i];
            auto c=b.control.lock();
            if(!c) {clear();guiEnabled=false;return;}
            auto pos=c->mParentRelativePosition.get();
            if(pos!=b.applied && pos!=b.origin) {clear();guiEnabled=false;return;}
            auto const& body=sim.snapshot()[i];
            auto delta=body.pose.center-body.widget.center();
            moved|=b.move(*c,b.origin+glm::vec2(float(delta.x),float(delta.y)));
        }
        if(moved) refreshHover(view);
    }
};
PauseLayer layer;
void beforeUI(ll::event::BeforeUIRenderEvent& event) {
    auto const request=toggleRequest.load();
    if(event.isCancelled() || (!request && !layer.owner)) return;
    auto const now=Clock::now();
    bool const fresh=request && now-Clock::time_point(Clock::duration(request))<std::chrono::milliseconds(250);
    if(request && !fresh) {
        auto expected=request;
        toggleRequest.compare_exchange_strong(expected,0);
    }
    auto& view=event.screenView();
    auto const name=view.getScreenName();
    if(name=="pause_screen" || name=="pause.pause_screen") {
        if(fresh && toggleRequest.exchange(0)) {
            guiEnabled=!guiEnabled.load();
            ll::mod::NativeMod::current()->getLogger().info("Menu physics enabled {}",guiEnabled.load());
        }
        if(guiEnabled || layer.owner) layer.frame(view,now);
    } else if(layer.owner && now-layer.last>std::chrono::milliseconds(250) &&
              (layer.buttons.front().control.expired() || name=="start_screen" || name=="start.start_screen")) {
        // The HUD and overlays continue rendering underneath the pause screen.
        // Retire only after native control release or a return to the title.
        layer.clear();
        guiEnabled=false;
    }
}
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
bool guiAvailable(){return hasGui.load();}
void resetGui(){toggleRequest=0;guiEnabled=false;}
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
    if(press.toggle) suspended.store(!paused(),std::memory_order_release);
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
    suspended=false;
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
            if(shortcuts.menuEvent(e.keyCode(),e.isDown(),e.isCancelled(),hasGui.load()))
                toggleRequest=Clock::now().time_since_epoch().count();
        },ll::event::EventPriority::Lowest);
    if(!hudListener) hudListener=bus.emplaceListener<ll::event::AfterUIRenderEvent>(draw);
    if(!guiListener) guiListener=bus.emplaceListener<ll::event::BeforeUIRenderEvent>(beforeUI);
    hasGui=guiListener!=nullptr;
    hasKeys=inputListener!=nullptr;
    hasHud=hudListener!=nullptr;
    if(!hasKeys || !hasHud) ll::mod::NativeMod::current()->getLogger().warn(
        "Physics shortcuts available {}, debug HUD available {}",keysAvailable(),hudAvailable());
}
bool stop() {
    suspended=false;
    hasGui=false;
    resetGui();
    hasBlocks=hasKeys=hasHud=ready=false;
    setDebug(false);
    auto& bus=ll::event::EventBus::getInstance();
    if(guiListener && !bus.removeListener(guiListener)) return false;
    guiListener.reset();
    layer.clear();
    if(inputListener && !bus.removeListener(inputListener)) return false;
    inputListener.reset();
    if(hudListener && !bus.removeListener(hudListener)) return false;
    hudListener.reset();
    reset();
    return true;
}
}
