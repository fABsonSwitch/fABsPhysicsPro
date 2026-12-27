#include "client/PhysicsMenu.h"
#include "PhysicsMenuApi.h"
#include "PhysicsMenuStore.h"
#include "ll/api/mod/NativeMod.h"
#include "LiveSettings.h"
#include <atomic>
#include <mutex>
#include <windows.h>

namespace physics_pro::menu {
namespace {
Store settings;
Changes pending;
std::atomic_bool changed{};
void queue(size_t index,double value) {
    if(pending.set(index,value)) changed.store(true,std::memory_order_release);
}
std::mutex guard;
bool registered=false;

Api const* lookup() {
    auto lib=GetModuleHandleW(L"ModMenuBE.dll");
    using GetApi=Api const*(*)(uint32_t);
    auto query=lib?reinterpret_cast<GetApi>(GetProcAddress(lib,"ModMenu_GetApi")):nullptr;
    auto api=query?query(1):nullptr;
    return api && api->usable()?api:nullptr;
}

void report(std::string_view file,char const* why) {
    if(auto owner=ll::mod::NativeMod::current())
        owner->getLogger().warn("ModMenuBE skipped {} ({})",file,why);
}

struct Handler {
    // Callback data points into a fixed-size array for the DLL's lifetime.
    template<class T> static T get(void* user) {
        std::lock_guard lock(guard);
        return T(static_cast<Field*>(user)->value);
    }
    template<class T> static void set(void* user,T value) {
        std::lock_guard lock(guard);
        auto& field=*static_cast<Field*>(user);
        auto const& control=options[&field-settings.fields.data()].control;
        if(field.visible && control.accepts(double(value)) && field.value!=double(value)) {
            field.value=double(value);
            queue(size_t(&field-settings.fields.data()),field.value);
        }
    }
    static void defaults(void* user) {
        std::lock_guard lock(guard);
        auto i=size_t(static_cast<Field*>(user)-settings.fields.data());
        auto tab=std::string_view(options[i].tab);
        for(;i<settings.fields.size() && options[i].tab==tab;++i)
            if(settings.fields[i].visible && settings.fields[i].value!=options[i].control.initial) {
                settings.fields[i].value=options[i].control.initial;
                queue(i,settings.fields[i].value);
            }
    }
    static void save(void*) noexcept {
        try {
            std::lock_guard lock(guard);
            if(auto n=settings.save(report))
                if(auto owner=ll::mod::NativeMod::current())
                    owner->getLogger().info("ModMenuBE saved {} physics files. Starred options require a restart.",n);
        } catch(...) {}
    }
};
}

bool take(Changes& changes) {
    if(!changed.load(std::memory_order_acquire))return false;
    std::unique_lock lock(guard,std::try_to_lock);
    if(!lock || !changed.load())return false;
    changes=pending;
    pending.dirty.reset();
    changed=false;
    return true;
}

void stop() noexcept {
    if(!registered) return;
    registered=false;
    if(auto api=lookup()) api->unregister(modId);
    Handler::save(nullptr);
    std::lock_guard lock(guard);
    pending={};changed=false;
    settings={};
}

void start(std::filesystem::path const& directory) noexcept {
    stop();
    try {
        auto api=lookup();
        auto owner=ll::mod::NativeMod::current();
        if(!api) {
            owner->getLogger().info("ModMenuBE unavailable. Physics settings use JSON files.");
            return;
        }
        {
            std::lock_guard lock(guard);
            settings.open(directory,report);
        }
        require(api->beginScreen(modId,"fABs’ Physics Pro"),"screen registration failed");
        registered=true;
        std::string_view tab;
        size_t controls=0,tabs=0;
        for(size_t i=0;i<settings.fields.size();++i) {
            auto& field=settings.fields[i];
            if(!field.visible) continue;
            auto const& option=options[i];
            if(tab!=option.tab) {
                tab=option.tab;
                require(api->addCategory(modId,option.tab,option.tab),"category registration failed");
                require(api->addHeader(modId,"Live on resume  |  * Restart Minecraft"),"header registration failed");
                auto resetId="reset_"+std::string(tab);
                require(api->addButton(modId,resetId.c_str(),"Reset this tab",
                        "Restore the client defaults for the controls on this tab.",Handler::defaults,&field),
                        "reset registration failed");
                ++tabs;
            }
            auto control=option;
            std::string label=option.label;
            if(!live(i)) label+=" *";
            control.label=label.c_str();
            require(addControl<Handler>(*api,control,&field),option.path);
            ++controls;
        }
        require(controls && api->setOnSave(modId,Handler::save,nullptr),"save registration failed");
        owner->getLogger().info("ModMenuBE registered {} physics settings in {} tabs",controls,tabs);
    } catch(std::exception const& e) {
        stop();
        report("physics settings",e.what());
    }
}
}
