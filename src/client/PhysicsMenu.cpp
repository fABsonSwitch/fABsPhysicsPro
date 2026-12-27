#include "client/PhysicsMenu.h"
#include "PhysicsMenuApi.h"
#include "PhysicsMenuStore.h"
#include "QuickSetupTab.h"
#include "PhysicsControlTab.h"
#include "WardrobeTab.h"
#include "client/WearableSelection.h"
#include "ll/api/mod/NativeMod.h"
#include "LiveSettings.h"
#include <atomic>
#include <mutex>
#include <windows.h>

namespace physics_pro::menu {
namespace {
Store settings;
quick::Tab quickSetup;
controls::Tab controlTab;
wardrobe::Tab outfits;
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

namespace db=dynamic_blocks;
template<class T,auto read,auto write>
struct BlockField {
    static T get(void*) {
        std::lock_guard lock(guard);
        return T(read(settings.editor.row));
    }
    static void set(void*,T value) noexcept {
        try {
            std::lock_guard lock(guard);
            write(settings.editor.row,value);
        } catch(...) {report("dynamic-blocks.json","cannot update field");}
    }
};
template<std::string db::Rule::*field>
struct BlockText {
    static void get(void*,char* out,uint32_t capacity) {
        if(!out || !capacity) return;
        std::lock_guard lock(guard);
        auto const& text=field!=nullptr?settings.editor.row.*field:settings.editor.status;
        auto n=text.copy(out,capacity-1);
        out[n]=0;
    }
    static void set(void*,char const* text) noexcept {
        try {
            std::lock_guard lock(guard);
            if constexpr(field!=nullptr) {
                if(field==&db::Rule::partner && settings.editor.row.type!=db::Type::Vine) return;
                if(text && std::strlen(text)<=512) settings.editor.row.*field=text;
            }
        } catch(...) {report("dynamic-blocks.json","cannot update text");}
    }
};
template<auto action>
void blockAction(void*) noexcept {
    try {
        std::lock_guard lock(guard);
        action(settings.editor);
    } catch(std::exception const& e) {report("dynamic-blocks.json",e.what());}
}
void addBlockEditor(Api const& api) {
    if(!api.addString || !settings.originals.contains(db::config::nativeFile)) return;
    require(api.addCategory(modId,"Mappings","Block mappings"),"mapping tab");
    require(api.addHeader(modId,"Apply each mapping, then restart Minecraft"),"mapping header");
    using Id=BlockText<&db::Rule::id>;
    using Link=BlockText<&db::Rule::partner>;
    using State=BlockText<nullptr>;
    auto button=[&](char const* key,char const* name,char const* help,Api::Action action) {
        require(api.addButton(modId,key,name,help,action,&settings.editor),key);
    };
    button("map_prev","Previous block","Discard unapplied fields and load the previous mapping.",
           blockAction<[](BlockEditor& e){e.advance(true);}>);
    button("map_next","Next block","Discard unapplied fields and load the next mapping.",
           blockAction<[](BlockEditor& e){e.advance(false);}>);
    using Type=BlockField<int64_t,[](auto const& r){return r.type;},[](auto&,int64_t v){
        if(v>=0 && v<=3) settings.editor.choose(db::Type(v));
    }>;
    require(api.addEnum(modId,"map_type","Physics type","A new type starts at its default block. The loaded type restores the loaded mapping.",
            "Vine or plant\0Door\0Trapdoor\0Hanging sign\0",Type::get,Type::set,&settings.editor),"mapping type");
    require(api.addString(modId,"map_id","Block ID","Enter a new namespaced ID to add it, or load an existing one before editing.",
            512,Id::get,Id::set,&settings.editor),"mapping ID");
    button("map_load","Load by ID","Reload the selected ID and discard unapplied fields.",
           blockAction<[](BlockEditor& e){e.load();}>);
    button("map_discard","Discard changes","Return to the loaded mapping. Applied mappings are kept.",
           blockAction<[](BlockEditor& e){e.discard();}>);
    auto number=[&]<auto read,auto write>(char const* key,char const* name,db::Range range) {
        using F=BlockField<double,read,write>;
        require(api.addFloat(modId,key,name,"",range.low,range.high,range.step,"%.2f",F::get,F::set,&settings.editor),key);
    };
    auto flag=[&]<auto read,auto write>(char const* key,char const* name,char const* help) {
        using F=BlockField<int,read,write>;
        require(api.addBool(modId,key,name,help,F::get,F::set,&settings.editor),key);
    };
    number.operator()<[](auto const& r){return r.scale.x;},[](auto& r,double v){
        if(db::hitbox.accepts(v)) r.scale.x=v;
    }>("map_scale_x","Hitbox width",db::hitbox);
    number.operator()<[](auto const& r){return r.scale.y;},[](auto& r,double v){
        if(db::hitbox.accepts(v)) r.scale.y=v;
    }>("map_scale_y","Hitbox height",db::hitbox);
    number.operator()<[](auto const& r){return r.scale.z;},[](auto& r,double v){
        if(db::hitbox.accepts(v)) r.scale.z=v;
    }>("map_scale_z","Hitbox depth",db::hitbox);
    number.operator()<[](auto const& r){return r.stiffness;},[](auto& r,double v){
        if(db::spring.accepts(v)) r.stiffness=v;
    }>("map_stiffness","Stiffness",db::spring);
    number.operator()<[](auto const& r){return r.damping;},[](auto& r,double v){
        if(db::damper.accepts(v)) r.damping=v;
    }>("map_damping","Damping",db::damper);
    flag.operator()<[](auto const& r){return r.linked;},[](auto& r,int v){
        r.linked=v!=0;
    }>("map_linked","Linked physics","Keep linked pieces together.");
    flag.operator()<[](auto const& r){return r.bottomFixed;},[](auto& r,int v){
        if(r.type==db::Type::Vine) r.bottomFixed=v!=0;
    }>("map_bottomFixed","Fixed at bottom","Vines and plants only.");
    flag.operator()<[](auto const& r){return r.noGravity;},[](auto& r,int v){
        if(r.type==db::Type::Vine) r.noGravity=v!=0;
    }>("map_noGravity","Disable gravity","Vines and plants only.");
    flag.operator()<[](auto const& r){return r.sideConnection;},[](auto& r,int v){
        if(r.type==db::Type::Vine) r.sideConnection=v!=0;
    }>("map_sideConnection","Side attachment","Vines and plants only.");
    flag.operator()<[](auto const& r){return r.collision;},[](auto& r,int v){
        if(r.type==db::Type::Door || r.type==db::Type::Trapdoor) r.collision=v!=0;
    }>("map_collision","Collision","Doors and trapdoors only.");
    require(api.addString(modId,"map_partner","Link partner","Optional second block ID for vines or plants.",
            512,Link::get,Link::set,&settings.editor),"mapping partner");
    button("map_apply","Apply mapping","Add a new ID or update the loaded mapping. Close the menu to save.",
           blockAction<[](BlockEditor& e){e.apply();}>);
    require(api.addString(modId,"map_status","Last action","Read only.",96,State::get,State::set,&settings.editor),"status");
    button("map_remove","Remove mapping","Remove the loaded mapping. Load an ID before removing it.",
           blockAction<[](BlockEditor& e){e.remove();}>);
    button("map_reset","Restore all mappings","Replace the list, including custom blocks, with the original 69 mappings.",
           blockAction<[](BlockEditor& e){e.reset();}>);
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
            bool const edited=settings.wardrobe && settings.wardrobe->dirty();
            if(auto n=settings.save(report))
                if(auto owner=ll::mod::NativeMod::current())
                    owner->getLogger().info("ModMenuBE saved {} physics files. Starred options require a restart.",n);
            if(edited && !settings.wardrobe->dirty()) {
                wearables::applyAssignments(settings.wardrobe->book());
                if(auto owner=ll::mod::NativeMod::current()) owner->getLogger().info("Wearable assignments applied");
            }
            quickSetup.saved();
            controlTab.save();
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
    controls::menuReady(false);
    registered=false;
    if(auto api=lookup()) api->unregister(modId);
    Handler::save(nullptr);
    std::lock_guard lock(guard);
    pending={};changed=false;
    quickSetup={};
    controlTab={};
    outfits={};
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
            quickSetup.open(settings,guard,queue,report);
            controlTab.open(settings,guard,report);
            settings.openWardrobe(wearables::installedCloth());
            outfits.open(settings,guard,wearables::localIdentity,report);
        }
        require(api->beginScreen(modId,"fABs’ Physics Pro"),"screen registration failed");
        registered=true;
        std::string_view tab;
        size_t controls=0,tabs=0;
        bool const setupFirst=!quickSetup.completion.done;
        if(setupFirst && quickSetup.add(*api)) ++tabs;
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
        if(outfits.add(*api)) ++tabs;
        addBlockEditor(*api);
        if(controlTab.add(*api)) ++tabs;
        if(!setupFirst && quickSetup.add(*api)) ++tabs;
        if(api->addString && settings.originals.contains(db::config::nativeFile)) ++tabs;
        require(controls && api->setOnSave(modId,Handler::save,nullptr),"save registration failed");
        physics_pro::controls::menuReady(true);
        owner->getLogger().info("ModMenuBE registered {} physics settings in {} tabs",controls,tabs);
    } catch(std::exception const& e) {
        stop();
        report("physics settings",e.what());
    }
}
}
