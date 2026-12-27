// Elytra-category cloth: eligibility, precedence and range.
#undef NDEBUG
#include "ClothAssignments.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <string_view>
namespace a=physics_pro::cloth::assignments;
namespace c=physics_pro::cloth;
using c::Route;

static bool layers(a::Plan const& plan,std::initializer_list<std::string_view> names) {
    if(plan.layers.size()!=names.size()) return false;
    size_t i=0;
    for(auto name:names) if(plan.layers[i++].name!=name) return false;
    return true;
}

int main() {
    a::Catalog catalog;
    auto add=[&](char const* name,char const* rules) {
        assert(catalog[name].read(a::Json::parse(rules)));
    };
    add("wings",R"({"category":"Elytra","parts":["body"]})");
    add("other-wings",R"({"category":"Elytra","parts":["body"]})");
    add("stiff-wings",R"({"category":"Elytra","parts":["body"],"dynamic":false})");
    add("cloak",R"({"category":"Back","parts":["body"]})");
    add("hood",R"({"category":"Head","parts":["head"]})");
    a::Book book;
    auto const assignments=a::Json::parse(R"({"entityCustomizations":{
        "minecraft:player":{"body":["wings"]},
        "physicsmod:yourself":{"body":["cloak"]},
        "physicsmod:player:Alex":{"body":["cloak","other-wings"],"head":["hood"]},
        "physicsmod:player:Stiff":{"body":["stiff-wings"]},
        "physicsmod:player:Pair":{"body":["wings","other-wings"]},
        "physicsmod:player:Cloak":{"body":["cloak"]},
        "physicsmod:player:Bare":{},
        "physicsmod:player:Gone":{"body":["not-installed"]},
        "user-id":{"body":["stiff-wings"]}
    }})");
    assert(book.read(assignments));
    auto remote=[](char const* name) {return a::Actor{"","minecraft:player",name,false};};
    auto plan=[&](a::Actor const& actor,c::Visibility view,c::Vec at={}) {
        return book.plan(actor,catalog,view,{},at);
    };
    c::Visibility worn,bare;
    worn.hasElytra=true;
    worn.skinCape=bare.skinCape=true;

    // Wings replace a worn elytra and never appear without one.
    auto p=plan(remote("Steve"),worn);
    assert(p.cape==Route::AssignedElytra && layers(p,{"wings"}));
    assert(p.layers[0].part=="body" && p.layers[0].dynamic);
    p=plan(remote("Steve"),bare);
    assert(p.cape==Route::DynamicCape && p.layers.empty());

    // The cape visibility setting does not affect a worn elytra.
    auto hiddenCape=worn;
    hiddenCape.showCape=false;
    assert(plan(remote("Steve"),hiddenCape).cape==Route::AssignedElytra);

    // Cloak and wings swap with the equipment. Other parts are unaffected.
    p=plan(remote("Alex"),worn);
    assert(p.cape==Route::AssignedElytra && layers(p,{"other-wings","hood"}));
    p=plan(remote("Alex"),bare);
    assert(p.cape==Route::AssignedBack && layers(p,{"cloak","hood"}));
    // A cloak alone neither covers nor replaces the stock elytra.
    p=plan(remote("Cloak"),worn);
    assert(p.cape==Route::Stock && p.layers.empty());

    // Only one set of wings is selected.
    assert(layers(plan(remote("Pair"),worn),{"wings"}));

    // Prioritized armor keeps the stock elytra, while an unworn one changes nothing.
    auto forced=worn;
    forced.forceArmor=true;
    p=plan(remote("Alex"),forced);
    assert(p.cape==Route::Stock && layers(p,{"hood"}));
    forced.hasElytra=false;
    p=plan(remote("Alex"),forced);
    assert(p.cape==Route::AssignedBack && layers(p,{"cloak","hood"}));

    // No usable wings: keep the stock elytra. An explicit empty map blocks the generic one.
    for(auto name:{"Bare","Gone"}) {
        p=plan(remote(name),worn);
        assert(p.cape==Route::Stock && p.layers.empty());
    }
    a::Book none;
    p=none.plan(remote("Steve"),catalog,worn,{},{});
    assert(p.cape==Route::Stock && p.layers.empty());

    // Range uses floored blocks. Distant wings stay assigned but follow rigidly.
    struct Distance {c::Vec at;bool dynamic;};
    for(auto const& d:{Distance{{0,0,48},true},Distance{{0,0,48.99},true},Distance{{0,0,49},false},
                       Distance{{0,0,-48},true},Distance{{0,0,-48.01},false}}) {
        p=plan(remote("Steve"),worn,d.at);
        assert(p.cape==Route::AssignedElytra && layers(p,{"wings"}) && p.layers[0].dynamic==d.dynamic);
    }
    p=plan(remote("Stiff"),worn);
    assert(p.cape==Route::AssignedElytra && layers(p,{"stiff-wings"}) && !p.layers[0].dynamic);

    // Disabled cloth and invisible players keep every stock layer.
    for(bool invisible:{false,true}) {
        auto off=worn;
        off.enabled=invisible;
        off.invisible=invisible;
        p=plan(remote("Alex"),off);
        assert(p.cape==Route::Stock && p.layers.empty() && p.hideArmor.empty() && p.hideParts.empty());
    }

    // UUID wins over the name and self entries, replacing the whole map.
    auto known=remote("Alex");
    known.uuid="user-id";
    assert(layers(plan(known,worn),{"stiff-wings"}));
    known.local=true;
    assert(layers(plan(known,worn),{"stiff-wings"}));
    known.uuid="unknown-id";
    known.local=false;
    assert(layers(plan(known,worn),{"other-wings","hood"}));

    // The local player ignores name and generic entries, even with no self entry.
    a::Actor self{"","minecraft:player","Alex",true};
    p=plan(self,worn);
    assert(p.cape==Route::Stock && p.layers.empty());
    p=plan(self,bare);
    assert(p.cape==Route::AssignedBack && layers(p,{"cloak"}));
    a::Book noSelf;
    auto const others=a::Json::parse(R"({"entityCustomizations":{
        "minecraft:player":{"body":["wings"]},"physicsmod:player:Alex":{"body":["wings"]}}})");
    assert(noSelf.read(others));
    p=noSelf.plan(self,catalog,worn,{},{});
    assert(p.cape==Route::Stock && p.layers.empty());
    assert(layers(noSelf.plan(remote("Alex"),catalog,worn,{},{}),{"wings"}));

    std::puts("Cloth wing eligibility, precedence and range passed");
}
