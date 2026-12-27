#pragma once
#include "QuickSetupReview.h"
#include "LiveSettings.h"
#include "PhysicsMenuStore.h"
#include <cstdio>
#include <mutex>

namespace physics_pro::menu::quick {
inline constexpr char marker[]="quick-setup.json";

struct Completion {
    std::string original;
    bool done=false;

    void read(fs::path const& dir) {
        *this={};
        auto const file=dir/marker;
        if(!fs::exists(file)) return;
        require(fs::file_size(file)<=4096,"setup marker too large");
        original=contents(file);
        auto const data=Json::parse(original);
        require(data.at("version").is_number_integer() && data.at("version")==1,"unknown setup version");
        bool normal=data.at("quickSetupNormalComplete").get<bool>();
        bool pro=data.at("quickSetupProCompleteV2").get<bool>();
        done=normal && pro;
    }
    void finish(fs::path const& dir,bool complete) {
        if(complete && done) return;
        if(!complete && original.empty()) {
            require(!fs::exists(dir/marker),"setup marker created externally");
            return;
        }
        auto const file=dir/marker;
        auto doc=original.empty()?Json{{"version",1}}:Json::parse(original);
        doc["quickSetupNormalComplete"]=complete;
        doc["quickSetupProCompleteV2"]=complete;
        auto bytes=doc.dump(4)+"\n";
        require(bytes.size()<=4096,"setup marker too large");
        if(!original.empty()) replaceFile(file,original,bytes);
        else {
            auto folder=file;
            folder+=".menu-tmp";
            auto temp=folder/"settings";
            require(fs::create_directory(folder),"setup save already in progress");
            std::error_code ec;
            try {
                std::ofstream out(temp,std::ios::binary);
                out.exceptions(std::ios::failbit|std::ios::badbit);
                out<<bytes;
                out.close();
                // Publish only if no file was created since this menu opened.
#ifdef _WIN32
                require(::_wrename(temp.c_str(),file.c_str())==0,"cannot create setup marker");
#else
                fs::create_hard_link(temp,file);
                fs::remove(temp,ec);
#endif
            } catch(...) {
                fs::remove(temp,ec);
                fs::remove(folder,ec);
                throw;
            }
            fs::remove(folder,ec);
        }
        original=std::move(bytes);
        done=complete;
    }
};

// One stable object for the lifetime of the registered ModMenuBE callbacks.
struct Tab {
    using Queue=void(*)(size_t,double);
    using Report=void(*)(std::string_view,char const*);
    struct Slot {Tab* owner;Topic topic;};
    std::array<Slot,cards.size()> slots{};
    Store* store{};
    std::mutex* guard{};
    Queue queue{};
    Report report{};
    Completion completion;
    Draft draft;
    size_t cursor{};
    bool enabled=false;

    void open(Store& settings,std::mutex& mutex,Queue onChange,Report onError) {
        *this={};
        store=&settings;
        guard=&mutex;
        queue=onChange;
        report=onError;
        try {
            completion.read(store->directory);
            for(size_t i=0;i<slots.size();++i) {
                Preview preview{};
                bool available=true;
                for(int64_t j=1;j<=cards[i].last;++j)
                    if(!plan(store->fields,Topic(i),j,preview)) {available=false;break;}
                if(available) {
                    slots[i]={this,Topic(i)};
                    enabled=true;
                }
            }
        } catch(std::exception const& e) {report(marker,e.what());}
    }

    // Always called under the same lock as Store::save.
    void saved() {
        // ModMenuBE owns screen dismissal. Never leave skip or reset armed
        // across a save, and keep the player's unconfirmed preset choices.
        if(draft.action!=Action::Apply) {
            draft.action=Action::Apply;
            cursor=0;
        }
        if(!draft.finishPending || store->editor.dirty) return;
        for(auto const& field:store->fields) if(field.dirty()) return;
        try {
            completion.finish(store->directory,draft.pendingComplete);
            draft.finishPending=false;
        } catch(std::exception const& e) {report(marker,e.what());}
    }

    static int64_t get(void* p) {
        auto& slot=*static_cast<Slot*>(p);
        std::lock_guard lock(*slot.owner->guard);
        return slot.owner->draft.selection[size_t(slot.topic)];
    }
    static void set(void* p,int64_t value) {
        auto& slot=*static_cast<Slot*>(p);
        std::lock_guard lock(*slot.owner->guard);
        if(slot.owner->draft.choose(slot.topic,value)) {
            slot.owner->draft.action=Action::Apply;
            slot.owner->cursor=0;
        }
    }
    static int64_t action(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        return int64_t(tab.draft.action);
    }
    static void select(void* p,int64_t value) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        if(value>=0 && value<=int64_t(Action::ResetProgress)) {
            tab.draft.action=Action(value);
            tab.cursor=0;
        }
    }
    static void reset(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        tab.draft.reset();
        tab.cursor=0;
    }
    static void advance(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        ++tab.cursor;
    }
    template<bool values>
    static void readReview(void* p,char* out,uint32_t capacity) noexcept {
        if(!out || !capacity) return;
        out[0]=0;
        auto& tab=*static_cast<Tab*>(p);
        try {
            std::lock_guard lock(*tab.guard);
            auto result=review(tab.draft,tab.store->fields,tab.cursor);
            if(result.field<count && !live(result.field)) result.setting+=" *";
            auto const& text=values?result.values:result.setting;
            auto n=text.copy(out,capacity-1);
            out[n]=0;
        } catch(...) {}
    }
    static void ignoreText(void*,char const*) {}
    void confirm() {
        auto const& current=*store;
        Preview preview{};
        require(draft.preview(current.fields,preview),"preset unavailable");
        std::map<std::string_view,bool> checked;
        for(size_t i=0;i<count;++i) if(preview[i]) {
            std::string_view file=options[i].file;
            if(checked.emplace(file,true).second)
                require(contents(current.directory/file)==current.originals.at(file),"changed externally, reopen settings");
        }
        require(draft.confirm(store->fields,queue),"invalid preset");
        cursor=0;
    }
    static void commit(void* p) noexcept {
        auto& tab=*static_cast<Tab*>(p);
        try {
            std::lock_guard lock(*tab.guard);
            tab.confirm();
        } catch(std::exception const& e) {tab.report(marker,e.what());}
    }

    bool add(Api const& api) {
        if(!enabled) return false;
        require(api.addCategory(modId,"QuickSetup","Quick setup"),"setup category");
        require(api.addHeader(modId,"Choose presets, then confirm. Restart to apply all changes."),"setup header");
        for(auto& slot:slots) if(slot.owner) {
            auto const& card=cards[size_t(slot.topic)];
            require(api.addEnum(modId,card.id,card.name,card.tip,card.labels,get,set,&slot),card.id);
        }
        require(api.addEnum(modId,"quick_action","On confirmation",
                "Skip and reset discard the draft and keep all physics settings. Reset puts Quick setup first next launch.",
                "Apply choices\0Skip setup\0Reset setup progress\0",action,select,this),"setup action");
        if(api.addString) {
            require(api.addString(modId,"quick_review","Preview","Read only. * Restart Minecraft for this change.",
                    128,readReview<false>,ignoreText,this),"setup preview");
            require(api.addString(modId,"quick_values","Before and after","Read only. Compares against current menu values.",
                    128,readReview<true>,ignoreText,this),"setup values");
            require(api.addButton(modId,"quick_next","Next change","Review each changed field before confirming.",
                    advance,this),"setup next");
        }
        require(api.addButton(modId,"quick_cancel","Cancel skip or reset",
                "Return to your choices without discarding them. Nothing is applied.",
                [](void* p){select(p,0);},this),"setup cancel");
        require(api.addButton(modId,"quick_clear","Clear choices","Discard unconfirmed choices.",reset,this),"setup clear");
        require(api.addButton(modId,"quick_confirm","Confirm",
                "Confirm the selected action. Close settings to save. Apply and skip put setup last next launch.",
                commit,this),"setup confirmation");
        return true;
    }
};
}
