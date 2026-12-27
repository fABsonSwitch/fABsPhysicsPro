#pragma once
#include "QuickSetup.h"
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
    void finish(fs::path const& dir) {
        if(done) return;
        auto const file=dir/marker;
        auto doc=original.empty()?Json{{"version",1}}:Json::parse(original);
        doc["quickSetupNormalComplete"]=true;
        doc["quickSetupProCompleteV2"]=true;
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
        done=true;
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
        if(!draft.finishPending || store->editor.dirty) return;
        for(auto const& field:store->fields) if(field.dirty()) return;
        try {
            completion.finish(store->directory);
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
        slot.owner->draft.choose(slot.topic,value);
    }
    static int64_t action(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        return tab.draft.skipping;
    }
    static void select(void* p,int64_t value) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        if(value==0 || value==1) tab.draft.skipping=value==1;
    }
    static void reset(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        tab.draft.reset();
    }
    void confirm() {
        auto const& current=*store;
        if(!draft.skipping) {
            Preview preview{};
            for(size_t i=0;i<slots.size();++i)
                require(plan(current.fields,Topic(i),draft.selection[i],preview),"preset unavailable");
            std::map<std::string_view,bool> checked;
            for(size_t i=0;i<count;++i) if(preview[i]) {
                std::string_view file=options[i].file;
                if(checked.emplace(file,true).second)
                    require(contents(current.directory/file)==current.originals.at(file),"changed externally, reopen settings");
            }
        }
        require(draft.confirm(store->fields,queue),"invalid preset");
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
                "Skip discards unconfirmed choices and leaves your other settings alone.",
                "Apply choices\0Skip setup\0",action,select,this),"setup action");
        require(api.addButton(modId,"quick_clear","Clear choices","Discard unconfirmed choices.",reset,this),"setup clear");
        require(api.addButton(modId,"quick_confirm","Confirm",
                "Apply or skip as selected above. Setup moves to the end next launch. You can run it again.",
                commit,this),"setup confirmation");
        return true;
    }
};
}
