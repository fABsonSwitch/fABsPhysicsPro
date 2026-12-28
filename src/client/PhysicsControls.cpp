#include "client/PhysicsControls.h"
#include "client/ClientPhysics.h"
#include "client/GuiContext.h"
#include "GuiLayer.h"
#include "mc/client/gui/controls/UIControl.h"
#include "PhysicsControlSettings.h"
#include "PhysicsMenuApi.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/KeyInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/memory/Hook.h"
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
struct RowLayer {
    gui::Screen sim;
    std::vector<std::weak_ptr<UIControl>> buttons;
    Clock::time_point last{};
    glm::vec2 extent{};
    // Real pointer. The view itself keeps the position in its native layout.
    std::optional<glm::vec2> pointer;
    ScreenView* owner{};
    MinecraftUIRenderContext* frameContext{};
    DWORD thread{};
    bool pause{},upright{};

    bool moving(ScreenView const& view) const {
        return owner==&view && thread==GetCurrentThreadId() && sim.mode()!=gui::State::Off;
    }
    void clear() {
        owner=nullptr;
        frameContext=nullptr;
        buttons.clear();
        pointer.reset();
        sim.close();
    }
    bool released() const {return buttons.empty() || buttons.front().expired();}
    static bool shown(UIControl const& c) {
        return (static_cast<unsigned>(c.mVisible) & static_cast<unsigned>(::ui::VisibilityFlag::Visible))!=0;
    }
    static gui::Rect area(UIControl& c) {
        if(c.mCachedPositionDirty) c._setCachedPosition();
        auto const p=c.mCachedPosition.get(),s=c.mSize.get();
        return {{p.x,p.y},{s.x,s.y}};
    }
    glm::vec2 map(glm::vec2 p) const {
        auto const q=gui::pointer(sim.snapshot(),{extent.x,extent.y},{p.x,p.y});
        return {float(q.x),float(q.y)};
    }
    // Bedrock recomputes hover only on pointer motion. Re-evaluate the last
    // point after moving all rows, without generating a click.
    void refresh(ScreenView& view) {
        if(!pointer || view.mInputMode!=InputMode::Mouse || !view.mHasFocus) return;
        auto const p=*pointer;
        if(std::isfinite(p.x) && std::isfinite(p.y) && p.x>=0 && p.y>=0)
            view._handlePointerLocation(p,FocusImpact::Neutral,true,false);
    }
    void finish(ScreenView& view) {
        auto const p=pointer;
        sim.close();
        if(p) {refresh(view);view.mPointerLocationPrevious.get()=*p;}
        clear();
    }
    void open(ScreenView& view,bool isPause,Clock::time_point now) {
        clear();
        owner=&view;
        pause=isPause;
        thread=GetCurrentThreadId();
        last=now;
    }
    bool begin(ScreenView& view) {
        extent=view.mSize.get();
        // Rows holding anything except images and text cannot be rotated.
        std::vector<UIControl const*> special;
        for(auto const* list:{&view.mCustomRendererControls.get(),&view.mTextEditBoxControls.get(),
                              &view.mSliderControls.get(),&view.mScrollViewControls.get()})
            for(auto const& entry:*list) if(entry) special.push_back(entry.get());
        std::vector<gui::Widget> widgets;
        for(auto const& input:view.mInputControls.get()) {
            if(!input || !shown(*input)) continue;
            std::vector<std::shared_ptr<UIControl>> chain{input};
            std::vector<gui::Rect> areas{area(*input)};
            size_t pick=0;
            bool row=false,clipped=false,hidden=false;
            for(unsigned depth=0;depth<12;++depth) {
                auto parent=chain.back()->mParent.lock();
                if(!parent) break;
                if(pause && parent->mName.get()=="button_panel") {row=true;pick=chain.size()-1;break;}
                clipped|=parent->mClipsChildren;
                hidden|=!shown(*parent);
                areas.push_back(area(*parent));
                chain.push_back(std::move(parent));
            }
            if(hidden || (pause?!row:clipped)) continue;
            if(!pause) pick=gui::climb(areas);
            auto const& control=chain[pick];
            auto const box=areas[pick];
            if(!gui::usable(box,{extent.x,extent.y})) continue;
            auto within=[&](UIControl const* child){
                if(child==control.get()) return true;
                for(auto p=child->mParent.lock();p;p=p->mParent.lock())
                    if(p.get()==control.get()) return true;
                return false;
            };
            if(std::any_of(special.begin(),special.end(),within)) continue;
            // Draws are matched to rows by place, so rows may not overlap.
            if(std::any_of(widgets.begin(),widgets.end(),[&](auto const& w){return box.overlaps({w.origin,w.size});})) continue;
            widgets.push_back({reinterpret_cast<uintptr_t>(control.get()),box.origin,box.size});
            buttons.push_back(control);
            if(buttons.size()==gui::Screen::maxWidgets) break;
        }
        // Buttons too long to turn inside the window still move upright.
        upright=!sim.open({extent.x,extent.y},widgets,false,true);
        bool const opened=!upright || sim.open({extent.x,extent.y},widgets,false,false);
        ll::mod::NativeMod::current()->getLogger().info("Menu physics: {} buttons, {} inputs, {} x {}, {}",buttons.size(),
            view.mInputControls->size(),extent.x,extent.y,!opened?"not started":upright?"upright":"rotating");
        if(!opened) return false;
        pointer=view.mPointerLocationPrevious.get();
        sim.enable(true);
        return true;
    }
    void frame(ScreenView& view,Clock::time_point now) {
        if(buttons.empty()) {
            // Wait for the entrance animation to settle the native layout.
            if(!guiEnabled) {clear();return;}
            last=now;
            if(!view.mIsEntering && !begin(view)) {clear();guiEnabled=false;}
            return;
        }
        bool valid=extent==view.mSize.get();
        for(size_t i=0;valid && i<buttons.size();++i) {
            auto c=buttons[i].lock();
            auto const& w=sim.snapshot()[i].widget;
            valid=c && shown(*c);
            if(!valid) break;
            auto const box=area(*c);
            auto const p=box.origin-w.origin,s=box.size-w.size;
            valid=p.squared()+s.squared()<.01;
        }
        // Somebody else changed the layout. The native screen is untouched.
        if(!valid) {finish(view);guiEnabled=false;return;}
        sim.enable(guiEnabled.load());
        sim.advance(std::chrono::duration<double>(now-last).count());
        last=now;
        if(sim.mode()==gui::State::Off) finish(view);
        else refresh(view);
    }
};
RowLayer layer;
std::atomic_bool ready{};

// Set while the game's own render function runs. The render event has to be
// raised before that, so its listeners always receive the game's context.
thread_local bool inside{};
// Lowest priority: event listeners and other hooks keep the game's context.
LL_TYPE_INSTANCE_HOOK(DrawRows,ll::memory::HookPriority::Lowest,ScreenView,&ScreenView::render,void,::UIRenderContext& context) {
    struct Scope {bool old=std::exchange(inside,true);~Scope(){inside=old;}} scope;
    if(!layer.moving(*this)) return origin(context);
    // Another renderer can supply a wrapper. Only use the native context
    // identified by the current render event.
    auto* native=std::exchange(layer.frameContext,nullptr);
    if(native!=&context) {
        layer.finish(*this);
        guiEnabled=false;
        return origin(context);
    }
    gui::RowContext rows(context,native->mScreenContext,layer.sim.snapshot());
    origin(rows);
    if(!rows.usable()) {layer.finish(*this);guiEnabled=false;}
}
LL_TYPE_INSTANCE_HOOK(PointRows,ll::memory::HookPriority::Lowest,ScreenView,&ScreenView::_handlePointerLocation,void,
                      glm::vec2 const& position,FocusImpact focus,bool motionless,bool stick) {
    if(!layer.moving(*this)) return origin(position,focus,motionless,stick);
    // Controller focus follows the native layout and needs no mapping.
    if(mInputMode==InputMode::GamePad) {layer.pointer.reset();return origin(position,focus,motionless,stick);}
    layer.pointer=position;
    origin(layer.map(position),focus,motionless,stick);
}
LL_TYPE_INSTANCE_HOOK(PressRows,ll::memory::HookPriority::Lowest,ScreenView,&ScreenView::handleButtonEvent,void,
                      uint id,ButtonState state,FocusImpact focus) {
    // A press uses the view's last position. Keep it the one under the row as
    // drawn now. The view may be gone after the event and is not touched then.
    if(layer.moving(*this) && layer.pointer && mInputMode!=InputMode::GamePad)
        mPointerLocationPrevious.get()=layer.map(*layer.pointer);
    origin(id,state,focus);
}
bool drawHooked{},pointHooked{},pressHooked{};
bool removeGuiHooks() {
    if(drawHooked && DrawRows::unhook()) drawHooked=false;
    if(pointHooked && PointRows::unhook()) pointHooked=false;
    if(pressHooked && PressRows::unhook()) pressHooked=false;
    return !drawHooked && !pointHooked && !pressHooked;
}
// All three are needed: a rotated row must never be drawn without its pointer
// mapping, nor mapped while it is drawn upright.
bool addGuiHooks() {
    if(!drawHooked) drawHooked=DrawRows::hook()>=0;
    if(!pointHooked) pointHooked=PointRows::hook()>=0;
    if(!pressHooked) pressHooked=PressRows::hook()>=0;
    if(drawHooked && pointHooked && pressHooked) return true;
    removeGuiHooks();
    return false;
}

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
    auto const kind=gui::menu(view.getScreenName());
    // The HUD and overlays continue rendering underneath the pause screen.
    // Retire only after native control release or on another menu's own frame.
    if(layer.owner && layer.owner!=&view && now-layer.last>std::chrono::milliseconds(250) &&
       (layer.released() || kind==gui::Menu::Other)) {
        layer.clear();
        guiEnabled=false;
    }
    if(kind==gui::Menu::None) return;
    // Screens can render below a dialog. Only the focused one takes the key.
    bool const front=kind==gui::Menu::Pause || (view.mHasFocus && !view.mIsExiting);
    if(fresh && front && (!layer.owner || layer.owner==&view)) {
        auto const api=ready.load()?lookup():nullptr;
        if(inside) {
            toggleRequest=0;
            ll::mod::NativeMod::current()->getLogger().warn("Menu physics unavailable with this hook order");
        } else if(toggleRequest.exchange(0) && (!api || !api->isMenuOpen())) {
            guiEnabled=!guiEnabled.load();
            if(guiEnabled && !layer.owner) layer.open(view,kind==gui::Menu::Pause,now);
            ll::mod::NativeMod::current()->getLogger().info("Menu physics enabled {}",guiEnabled.load());
        }
    }
    if(layer.owner==&view && !inside) {
        layer.frame(view,now);
        if(layer.moving(view)) layer.frameContext=&event.uiRenderContext();
    }
}
std::mutex inputMutex,displayMutex;
std::atomic_bool debug{},hasBlocks{},hasKeys{},hasHud{};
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
    bool const hooked=guiListener && addGuiHooks();
    if(guiListener && !hooked) ll::mod::NativeMod::current()->getLogger().warn("Menu physics unavailable");
    hasGui=hooked;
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
    if(!removeGuiHooks()) return false;
    if(inputListener && !bus.removeListener(inputListener)) return false;
    inputListener.reset();
    if(hudListener && !bus.removeListener(hudListener)) return false;
    hudListener.reset();
    reset();
    return true;
}
}
