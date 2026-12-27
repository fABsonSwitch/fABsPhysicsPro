#pragma once
#include "PhysicsMenuApi.h"
#include "PhysicsMenuStore.h"
#include <mutex>

namespace physics_pro::menu::wardrobe {
namespace e=cloth::editor;
namespace a=cloth::assignments;
struct OptionRow {
    std::string category,labels;
    std::vector<e::Assignment> values;
    void append(std::string const& text,e::Assignment value) {
        labels+=text;
        labels.push_back('\0');
        values.push_back(std::move(value));
    }
};
struct Tab {
    using Identity=std::string(*)();
    using Notify=void(*)(std::string_view,char const*);
    Store* store{};
    std::mutex* guard{};
    Identity identity{};
    Notify report{};
    struct Row : OptionRow {Tab* host{};};
    std::vector<Row> rows;
    int64_t target{};
    std::string player;
    std::string key() const {
        if(target==0) return e::yourself;
        if(target==1) return e::allPlayers;
        return e::playerKey(player);
    }
    void open(Store& settings,std::mutex& gate,Identity owner,Notify notify) {
        store=&settings;guard=&gate;identity=owner;report=notify;
        rows.clear();target=0;player.clear();
        if(!store->wardrobe) return;
        for(auto const& category:store->wardrobe->categories()) {
            Row row;
            row.category=category;
            row.host=this;
            row.append("None",{});
            for(auto const& item:store->wardrobe->list(e::yourself,{category,{}})) {
                auto parts=item.parts;
                if(parts.empty()) parts={"body","head","left_arm","right_arm","left_leg","right_leg"};
                for(auto const& part:parts) {
                    auto bone=a::playerPart(part);
                    if(bone!="body" && bone!="head" && bone!="left_arm" && bone!="right_arm" &&
                       bone!="left_leg" && bone!="right_leg") continue;
                    auto label=item.name;
                    if(parts.size()>1) label+=" ("+part+")";
                    row.append(label,{part,item.name});
                }
            }
            if(row.values.size()>1) rows.emplace_back(std::move(row));
        }
    }
    int64_t selected(Row const& row) const {
        auto const id=key();
        if(!e::storable(id)) return 0;
        a::Actor actor;
        actor.type=actor.uuid=id;
        if(target==0) {
            actor.local=true;
            actor.uuid=identity();
        }
        auto const* slots=store->wardrobe->book().resolve(actor);
        if(!slots) return 0;
        for(size_t i=1;i<row.values.size();++i) {
            auto const& option=row.values[i];
            auto part=slots->find(option.part);
            if(part!=slots->end() && a::contains(part->second,option.name)) return int64_t(i);
        }
        return 0;
    }
    bool choose(Row const& row,int64_t value) {
        auto const id=key();
        if(value<0 || size_t(value)>=row.values.size() || !e::storable(id)) return false;
        auto const& option=row.values[size_t(value)];
        auto next=*store->wardrobe;
        auto uuid=target==0?identity():std::string{};
        if(!uuid.empty() && !next.beginLocal(uuid).ok())return false;
        auto result=value?next.select(id,option.name,option.part):next.clear(id,row.category);
        if(!result.ok())return false;
        if(!uuid.empty() && !next.finish(uuid).ok())return false;
        *store->wardrobe=std::move(next);
        return true;
    }
    static int64_t get(void* p) noexcept {
        auto& row=*static_cast<Row*>(p);
        try {
            std::lock_guard lock(*row.host->guard);
            return row.host->selected(row);
        } catch(...) {return 0;}
    }
    static void set(void* p,int64_t value) noexcept {
        auto& row=*static_cast<Row*>(p);
        auto& tab=*row.host;
        try {
            std::lock_guard lock(*tab.guard);
            if(tab.choose(row,value)) return;
        } catch(...) {}
        tab.report(clothFile,"could not change the wearable for this player");
    }
    static int64_t getTarget(void* p) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        return tab.target;
    }
    static void setTarget(void* p,int64_t n) {
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        if(n>=0 && n<=2) tab.target=n;
    }
    static void getName(void* p,char* out,uint32_t cap) {
        if(!cap || !out) return;
        auto& tab=*static_cast<Tab*>(p);
        std::lock_guard lock(*tab.guard);
        auto n=tab.player.copy(out,cap-1);
        out[n]=0;
    }
    static void setName(void* p,char const* value) noexcept {
        auto& tab=*static_cast<Tab*>(p);
        try {
            std::lock_guard lock(*tab.guard);
            tab.player=value && e::storable(e::playerKey(value))?value:"";
        } catch(...) {}
    }
    bool add(Api const& api) {
        if(rows.empty())return false;
        require(api.addCategory(modId,"Wearables","Wearables"),"wearable tab");
        require(api.addHeader(modId,"Choose an outfit. Save to wear it in third person."),"outfit header");
        require(api.addEnum(modId,"outfit_target","Apply to","A named outfit overrides the default for other players.",
            api.addString?"My player\0Other players\0Named player\0":"My player\0Other players\0",
            getTarget,setTarget,this),"outfit target");
        if(api.addString)require(api.addString(modId,"outfit_name","Player name",
            "For a named player, enter their exact in-game name before choosing an outfit.",128,getName,setName,this),"outfit name");
        for(size_t i=0;i<rows.size();++i) {
            auto& row=rows[i];
            auto id="outfit_"+std::to_string(i);
            require(api.addEnum(modId,id.c_str(),row.category.c_str(),
                row.category=="Elytra"?"Shown when an elytra is equipped.":"Incompatible pieces are removed automatically.",
                row.labels.c_str(),get,set,&row),"wearable choice");
        }
        return true;
    }
};
} // namespace physics_pro::menu::wardrobe
