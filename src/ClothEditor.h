#pragma once
#include "ClothAssignments.h"
#include <set>
#include <utility>

namespace physics_pro::cloth::editor {
using assignments::Book;
using assignments::Catalog;
using assignments::Json;
using assignments::Names;
using assignments::Slots;

inline constexpr char yourself[]="physicsmod:yourself",allPlayers[]="minecraft:player",
                      playerPrefix[]="physicsmod:player:";

enum class Status {Changed,Unchanged,BadIdentity,UnknownWearable,BadCategory,BadPart,PartRequired,LimitReached};
struct Assignment {
    std::string part,name;
    auto operator<=>(Assignment const&) const=default;
};
struct Result {
    Status status=Status::Unchanged;
    std::vector<Assignment> replaced; // other wearables this edit took off
    bool ok() const {return status==Status::Changed || status==Status::Unchanged;}
};
struct Filter {std::string category,part;}; // an empty field matches everything
struct Item {
    std::string name,category;
    Names parts;    // allowed parts. Empty means any part, chosen by the caller.
    Names assigned; // parts that currently hold it for this identity
    bool selected() const {return !assigned.empty();}
};

// Menu text can hold bytes that JSON is unable to store.
inline bool storable(std::string_view key) {
    if(!assignments::text(key)) return false;
    try {(void)Json(std::string(key)).dump();return true;}
    catch(Json::exception const&) {return false;}
}
inline std::string playerKey(std::string_view name) {
    return name.empty()?std::string{}:playerPrefix+std::string(name);
}

// Edits physics_cloth_config.json without file access. Only the edited
// identity is rewritten, so display settings, unknown fields and every other
// identity keep their original JSON. A failed call changes nothing.
class Editor {
    Json source{{"version",""},{"entityCustomizations",Json::object()}};
    Book entries;
    Catalog wearables;
    std::optional<Slots> selfBefore;
    bool edited{};

    static std::optional<Slots> slots(Book const& book,std::string const& identity) {
        assignments::Actor actor;
        actor.uuid=actor.type=identity;
        auto const* found=book.resolve(actor);
        return found?std::optional<Slots>{*found}:std::nullopt;
    }
    // List order and empty lists carry no meaning in the reference config.
    static std::set<Assignment> flat(std::optional<Slots> const& slots) {
        std::set<Assignment> out;
        if(slots) for(auto const& [part,names]:*slots) for(auto const& name:names) out.insert({part,name});
        return out;
    }
    Result commit(std::string const& identity,std::optional<Slots> next) {
        if(next) {
            std::erase_if(*next,[](auto const& pair){return pair.second.empty();});
            if(next->empty()) next.reset();
        }
        auto const before=slots(entries,identity);
        auto const old=flat(before),now=flat(next);
        if(before.has_value()==next.has_value() && old==now) return {};
        Json document=source;
        auto& maps=document["entityCustomizations"];
        if(!maps.is_object()) maps=Json::object();
        if(next) maps[identity]=*next;
        else maps.erase(identity);
        Book checked;
        if(!checked.read(document) || flat(slots(checked,identity))!=now) return {Status::LimitReached,{}};
        Result result{Status::Changed,{}};
        for(auto const& item:old) {
            bool const kept=std::any_of(now.begin(),now.end(),[&](auto const& other){return other.name==item.name;});
            if(!kept) result.replaced.push_back(item);
        }
        source=std::move(document);
        entries=std::move(checked);
        edited=true;
        return result;
    }
public:
    explicit Editor(Catalog catalog={}):wearables(std::move(catalog)) {}
    // Pass the whole parsed file. On false, keep the file and offer no edits.
    bool open(Json document) {
        if(!document.is_object()) return false;
        Book next;
        if(document.contains("entityCustomizations")) {
            if(!next.read(document)) return false;
        } else {
            // Settings-only files are valid. Still check their version field.
            Json probe=document;
            probe["entityCustomizations"]=Json::object();
            if(!next.read(probe)) return false;
        }
        source=std::move(document);
        entries=std::move(next);
        selfBefore=slots(entries,yourself);
        edited=false;
        return true;
    }
    Json const& document() const {return source;}
    Book const& book() const {return entries;}
    bool dirty() const {return edited;}
    void saved() {edited=false;}

    // The local player, everyone, then named players, as the Java menu lists
    // them. Other stored identities follow. Add entity types from the game.
    Names identities() const {
        Names out{yourself,allPlayers},rest;
        auto const maps=source.find("entityCustomizations");
        if(maps!=source.end()) for(auto const& [key,value]:maps->items()) {
            if(key==yourself || key==allPlayers) continue;
            (key.starts_with(playerPrefix)?out:rest).push_back(key);
        }
        out.insert(out.end(),rest.begin(),rest.end());
        return out;
    }
    Names categories() const {
        std::set<std::string> sorted;
        for(auto const& pair:wearables) sorted.insert(pair.second.category);
        return {sorted.begin(),sorted.end()};
    }
    std::vector<Item> list(std::string const& identity,Filter const& filter={}) const {
        auto const current=slots(entries,identity);
        std::vector<Item> out;
        for(auto const& [name,rule]:wearables) {
            if(!filter.category.empty() && rule.category!=filter.category) continue;
            Item item{name,rule.category,rule.parts,{}};
            if(current) for(auto const& [part,names]:*current)
                if((filter.part.empty() || part==filter.part) && assignments::contains(names,name)) item.assigned.push_back(part);
            if(filter.part.empty() || rule.allowed(filter.part) || item.selected()) out.push_back(std::move(item));
        }
        return out;
    }
    // Assignments whose model is not installed. Edits never remove these.
    std::vector<Assignment> unknown(std::string const& identity) const {
        std::vector<Assignment> out;
        for(auto const& item:flat(slots(entries,identity))) if(!wearables.contains(item.name)) out.push_back(item);
        return out;
    }

    // Replaces the wearable of the same category on any part, and any that
    // excludes or is excluded by the new one. The part defaults to the first
    // allowed one. A wearable that allows every part needs an explicit choice.
    Result select(std::string const& identity,std::string const& name,std::string const& part={}) {
        if(!storable(identity)) return {Status::BadIdentity,{}};
        auto const found=wearables.find(name);
        if(found==wearables.end() || !storable(name)) return {Status::UnknownWearable,{}};
        auto const& rule=found->second;
        if(part.empty() && rule.parts.empty()) return {Status::PartRequired,{}};
        if(!part.empty() && (!storable(part) || !rule.allowed(part))) return {Status::BadPart,{}};
        Book next=entries;
        if(!next.setCategory(identity,rule.category,name,wearables,part)) return {Status::LimitReached,{}};
        return commit(identity,slots(next,identity));
    }
    // The menu's empty row. Clears one category on every part.
    Result clear(std::string const& identity,std::string const& category) {
        if(!storable(identity)) return {Status::BadIdentity,{}};
        if(!storable(category)) return {Status::BadCategory,{}};
        auto next=slots(entries,identity);
        if(!next) return {};
        for(auto& pair:*next) std::erase_if(pair.second,[&](auto const& name){
            auto const found=wearables.find(name);
            return found!=wearables.end() && found->second.category==category;
        });
        return commit(identity,std::move(next));
    }
    // Clears the installed wearables on one part, or only the named one.
    Result clearPart(std::string const& identity,std::string const& part,std::string const& name={}) {
        if(!storable(identity)) return {Status::BadIdentity,{}};
        if(!storable(part)) return {Status::BadPart,{}};
        if(!name.empty() && !wearables.contains(name)) return {Status::UnknownWearable,{}};
        auto next=slots(entries,identity);
        if(!next) return {};
        if(auto const found=next->find(part);found!=next->end()) std::erase_if(found->second,[&](auto const& other){
            return wearables.contains(other) && (name.empty() || other==name);
        });
        return commit(identity,std::move(next));
    }
    // Start an edit from the same UUID override the renderer currently uses.
    // Invoke only on a draft, never when opening or browsing the menu.
    Result beginLocal(std::string const& uuid) {
        if(!storable(uuid))return {Status::BadIdentity,{}};
        auto profile=slots(entries,uuid);
        if(!profile)return {};
        auto result=commit(yourself,profile);
        if(result.ok())selfBefore=profile;
        return result;
    }
    // Call when the menu closes. An entry under the player's own UUID wins
    // over "yourself", so Java copies a changed selection there, or removes
    // the UUID entry when nothing is worn. An unchanged selection leaves it.
    Result finish(std::string const& uuid) {
        auto const self=slots(entries,yourself);
        if(flat(self)==flat(selfBefore)) return {};
        if(!storable(uuid)) return {Status::BadIdentity,{}};
        auto result=commit(uuid,self);
        if(result.ok()) selfBefore=self;
        return result;
    }
};
} // namespace physics_pro::cloth::editor
