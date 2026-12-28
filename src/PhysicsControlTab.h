#pragma once
#include "PhysicsControlSettings.h"
#include "PhysicsMenuApi.h"
#include "client/PhysicsControls.h"
#include <mutex>
#include <optional>

namespace physics_pro::controls {
struct Tab {
    struct Slot {Tab* tab;Action action;};
    std::array<Slot,Count> slots{};
    menu::Store* store{};
    std::mutex* guard{};
    Profile::Report report{};
    Profile profile;
    std::optional<Choices> picker;
    std::array<bool,Count> visible{};

    void open(menu::Store& settings,std::mutex& mutex,Profile::Report log) {
        store=&settings;guard=&mutex;report=log;
        profile.open(settings.directory,Profile::grabCode(settings),report);
        picker.emplace(profile.saved);
        visible[Grab]=grabAvailable() && settings.originals.contains(blockFile);
        visible[Menu]=profile.editable && keysAvailable() && menuAvailable();
        visible[Debug]=profile.editable && keysAvailable() && hudAvailable();
        visible[Gui]=profile.editable && keysAvailable() && guiAvailable();
        visible[Toggle]=profile.editable && keysAvailable();
    }
    void save() {
        if(!store || profile.saved.code==profile.draft.code) return;
        profile.persist(*store,report);
        apply(profile.resolved());
    }
    static int64_t get(void* p) {
        auto [tab,action]=*static_cast<Slot*>(p);
        std::lock_guard lock(*tab->guard);
        return tab->picker->index(tab->profile.draft.code[action]);
    }
    static void set(void* p,int64_t value) {
        auto [tab,action]=*static_cast<Slot*>(p);
        std::lock_guard lock(*tab->guard);
        auto const& codes=tab->picker->codes;
        if(value>=0 && size_t(value)<codes.size()) tab->profile.draft.choose(action,codes[size_t(value)]);
    }
    static void defaults(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        auto& keys=tab.profile.draft;
        for(auto action:{Grab,Debug,Menu,Gui,Toggle}) if(tab.visible[action]) keys.choose(action,0);
        if(tab.visible[Menu]) keys.choose(Menu,menuDefault);
        if(tab.visible[Gui]) keys.choose(Gui,guiDefault);
        resetGui();
        setDebug(false);
    }
    bool add(menu::Api const& api) {
        if(!hudAvailable() && !visible[Grab] && !visible[Menu] && !visible[Toggle] && !visible[Gui]) return false;
        using menu::modId;
        require(api.addCategory(modId,"controls","Controls"),"controls category");
        require(api.addHeader(modId,"Keyboard  |  Unbind a key before reusing it"),"controls header");
        auto bind=[&](Action action,char const* id,char const* label,char const* hint){
            if(!visible[action]) return;
            slots[action]={this,action};
            require(api.addEnum(modId,id,label,hint,picker->labels.c_str(),get,set,&slots[action]),id);
        };
        bind(Grab,"grabKeyCode","Grab debris","Hold while aiming at a loose block fragment. Release to drop it.");
        bind(Menu,menuKey,"Open physics settings","Open this ModMenuBE screen during gameplay.");
        bind(Debug,debugKey,"Toggle debug overlay","Show or hide the client effects timings and counts.");
        bind(Toggle,toggleKey,"Toggle client physics","Clear client effects and press again to restore them. Server rules and shader selection stay unchanged.");
        bind(Gui,guiKey,"Menu physics","Press while paused to move the buttons. Press again to return them to their original positions.");
        if(hudAvailable()) require(api.addBool(modId,"physicsDebug","Show debug overlay",
            "This session only. Measures CPU time in the client effects tick.",
            [](void*){return int(debugEnabled());},[](void*,int value){setDebug(value!=0);},nullptr),"debug display");
        require(api.addButton(modId,"resetControls","Reset controls","Restore shortcut defaults and hide the overlay.",
            defaults,this),"reset controls");
        return true;
    }
};
}
