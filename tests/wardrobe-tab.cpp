#undef NDEBUG
#include "WardrobeTab.h"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace physics_pro::menu;
namespace a=physics_pro::cloth::assignments;

int main() {
    for(auto const& pair:std::array<std::pair<std::string_view,std::string_view>,5>{{
        {"leftArm","left_arm"},{"rightarm","right_arm"},{"leftLeg","left_leg"},
        {"rightLeg","right_leg"},{"leftSleeve","left_sleeve"}}}) {
        assert(a::playerPart(pair.first)==pair.second);
        assert(a::includesPart({std::string(pair.first)},pair.second));
    }
    assert(!a::includesPart({"left_arm"},"rightArm"));
    assert(a::visibilityPart("rightKneeFrontPants")=="right_pants");
    assert(a::visibilityPart("leftShin")=="left_leg");
    assert(a::visibilityPart("rightLowerSleeve")=="right_sleeve");
    assert(a::visibilityPart("leftElbow")=="left_arm");
    assert(a::visibilityPart("rightItem")=="rightItem");
    assert(a::playerPart("rightShin")=="rightShin");
    auto path=fs::temp_directory_path()/("wardrobe-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(path));
    assert(fs::create_directory(path/"cloth"));
    auto file=path/clothFile;
    unsigned errors=0;
    auto report=[&](auto,auto){++errors;};
    a::Catalog catalog;
    assert(catalog["Cape"].read(Json::parse(R"({"category":"Back","parts":["body"]})")));
    assert(catalog["Shirt"].read(Json::parse(R"({"category":"Body","parts":["body"],"breaks":["Back"]})")));
    assert(catalog["Sleeve"].read(Json::parse(R"({"category":"Arm","parts":["left_arm","right_arm"]})")));
    Store store;
    store.open(path,report);
    store.openWardrobe(catalog);
    assert(store.wardrobe && !errors && !fs::exists(file));
    std::mutex guard;
    wardrobe::Tab tab;
    tab.open(store,guard,[]{return std::string("player-uuid");},[](auto,auto){assert(false);});
    assert(tab.rows.size()==3);
    auto& arm=tab.rows[0];auto& cape=tab.rows[1];auto& shirt=tab.rows[2];
    assert(!tab.choose(arm,-1) && !tab.choose(arm,3));
    assert(tab.choose(arm,2) && tab.selected(arm)==2);
    assert(tab.choose(cape,1) && tab.selected(cape)==1);
    assert(tab.choose(shirt,1) && !tab.selected(cape));
    tab.target=2;
    assert(!tab.choose(cape,1));
    tab.player="Alex";
    assert(tab.choose(cape,1) && tab.selected(arm)==0);
    tab.target=1;
    assert(tab.choose(arm,1));
    for(size_t i=0;i<std::size(options);++i)if(options[i].file==clothFile && options[i].path=="/smooth"sv)
        store.fields[i].value=1;
    assert(store.save(report)==1 && !errors && !store.wardrobe->dirty());
    auto data=Json::parse(contents(file));
    assert(data.at("smooth")==true);
    auto const& maps=data.at("entityCustomizations");
    assert(maps.at("player-uuid")==maps.at("physicsmod:yourself"));
    assert(maps.at("player-uuid").at("right_arm").at(0)=="Sleeve");
    assert(maps.at("minecraft:player").at("left_arm").at(0)=="Sleeve");
    assert(maps.at("physicsmod:player:Alex").at("body").at(0)=="Cape");
    tab.target=0;
    // A pre-existing account outfit wins over the fallback. Editing a
    // different slot must keep that account's sleeve and other players.
    auto overrideDoc=data;
    overrideDoc["entityCustomizations"]["player-uuid"]=Json::parse(R"({"left_arm":["Sleeve"],"body":["Shirt"]})");
    assert(store.wardrobe->open(overrideDoc));
    assert(tab.selected(arm)==1 && !store.wardrobe->dirty());
    assert(tab.choose(shirt,0));
    assert(tab.selected(arm)==1 && !tab.selected(shirt));
    auto const& changedMaps=store.wardrobe->document().at("entityCustomizations");
    assert(changedMaps.at("player-uuid")==changedMaps.at("physicsmod:yourself"));
    assert(changedMaps.at("physicsmod:player:Alex")==maps.at("physicsmod:player:Alex"));
    {std::ofstream changed(file);changed<<"{}";}
    assert(!store.save(report) && errors==1 && store.wardrobe->dirty() && contents(file)=="{}");
    fs::remove(file);fs::remove(path/"cloth");fs::remove(path);
    std::cout<<"Wearable targets, rig aliases, conflicts and concurrent saves passed\n";
}
