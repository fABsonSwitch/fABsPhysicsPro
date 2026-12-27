#pragma once
#include "DynamicBlockConfig.h"

namespace physics_pro::menu {
// The active game owns its catalog until restart. Browsing never commits an edit.
struct BlockEditor {
    dynamic_blocks::Draft draft;
    dynamic_blocks::Rule row;
    std::string loaded; // mapping the fields came from, empty when none
    bool dirty=false;
    std::string status;

    void open(dynamic_blocks::Draft source) {
        draft=std::move(source);
        dirty=false;
        select(0);
    }
    void select(size_t i) {
        if(draft.rows.empty()) {
            row={};
            status="No mappings";
        } else {
            row=draft.rows.at(i);
            status="Mapping "+std::to_string(i+1)+" of "+std::to_string(draft.rows.size());
        }
        loaded=row.id;
    }
    size_t find(std::string_view id) const {
        size_t i=0;
        for(auto const& r:draft.rows) {
            if(r.id==id) break;
            ++i;
        }
        return i;
    }
    size_t index() const {return find(row.id);}
    void advance(bool back) {
        auto const n=draft.rows.size(),i=index();
        if(!n || i==n) select(0);
        else select((i+(back?n-1:1))%n);
    }
    void load() {
        auto const i=index();
        if(i<draft.rows.size()) select(i);
        else status="No mapping for this block";
    }
    // Back to the loaded mapping, dropping unapplied fields, ID and type.
    void discard() {
        auto const i=find(loaded);
        select(i<draft.rows.size()?i:0);
        if(!draft.rows.empty()) status="Unapplied changes discarded";
    }
    // A new type starts at its default block. The loaded mapping stays the
    // edit target, so entering its ID again converts it. Returning to its
    // own type restores it instead of offering blank defaults for that ID.
    void choose(dynamic_blocks::Type type) {
        if(row.type==type) return;
        auto const i=find(loaded);
        if(i<draft.rows.size() && draft.rows[i].type==type) {select(i);return;}
        row=dynamic_blocks::newRule(type);
        status="New type defaults. Set the block ID.";
    }
    void apply() {
        if(!dynamic_blocks::validId(row.id)) {status="Use namespace:block";return;}
        if(!row.partner.empty() && !dynamic_blocks::validId(row.partner)) {status="Check partner ID";return;}
        if(row.id!=loaded && index()<draft.rows.size()) {
            status="Not applied. ID already mapped, use Load by ID first.";
            return;
        }
        draft.put(row);
        loaded=row.id;
        dirty=true;
        status="Mapping applied. Restart to activate.";
    }
    void remove() {
        if(row.id!=loaded) {
            status=index()<draft.rows.size()?"Not removed. Use Load by ID first.":"Not removed. No mapping for this block.";
            return;
        }
        if(!draft.erase(row.id)) {status="No mapping for this block";return;}
        dirty=true;
        select(0);
        status="Mapping removed. Restart to activate.";
    }
    void reset() {
        draft.resetMappings();
        dirty=true;
        select(0);
        status="Default mappings restored";
    }
    void merge(nlohmann::json& target) const {
        namespace cfg=dynamic_blocks::config;
        // Reuse the typed merge so custom fields survive unrelated edits.
        auto merged=cfg::toJava(cfg::document(draft),nlohmann::json::object(),target);
        target[cfg::rowsKey]=std::move(merged.blocks.at(cfg::rowsKey));
    }
};
}
