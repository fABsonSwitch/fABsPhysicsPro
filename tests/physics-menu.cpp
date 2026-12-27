#include "PhysicsMenuApi.h"
#include "LiveSettings.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <limits>
#include <set>

#if __has_include(<nlohmann/json.hpp>)
#include "PhysicsMenuStore.h"
#include <chrono>
#endif

namespace {
using namespace physics_pro::menu;

static void schema() {
    std::set<std::string> ids,tabs;
    std::string last;
    for(auto const& spec:options) {
        assert(ids.insert(fieldId(spec)).second);
        if(spec.tab!=last) {
            last=spec.tab;
            assert(tabs.insert(last).second);
        }
        auto const& c=spec.control;
        assert(c.accepts(c.initial) && c.accepts(c.low) && c.accepts(c.high));
        assert(!c.accepts(c.low-1) && !c.accepts(c.high+1));
        assert(!c.accepts(std::numeric_limits<double>::infinity()));
        assert(!c.accepts(std::numeric_limits<double>::quiet_NaN()));
        if(c.kind!=Kind::Slider) assert(!c.accepts(.5));
        if(c.kind==Kind::Choice) {
            char const* label=c.labels;
            for(int i=0;i<=c.high;++i) {
                assert(*label && c.decode(c.encode(i))==i);
                label+=std::strlen(label)+1;
            }
            assert(!*label);
            if(c.skip>=0) assert(!c.accepts(c.decode(c.skip)));
        }
    }
    assert(tabs.size()==11 && mobType.encode(5)==6 && mobType.encode(6)==7);
    assert(impact.initial==1 && volume.initial==1);
    auto liquid=[](std::string_view field) {
        for(auto const& spec:options)
            if(field==spec.path && std::string_view(spec.file)=="liquids.json") return spec.control;
        throw std::logic_error("missing liquid control");
    };
    auto const amount=liquid("/liquidComputeAmount");
    auto const size=liquid("/liquidComputeParticleSize");
    auto const shrink=liquid("/liquidComputeShrinkTime");
    assert(amount.low==1 && amount.high==256 && amount.kind==Kind::Integer);
    assert(size.low==.02 && size.high==.25 && size.step==.005);
    assert(shrink.low==0 && shrink.high==10 && shrink.step==.1);
    std::cout<<ids.size()<<" settings in "<<tabs.size()<<" categories checked\n";
}

#if __has_include(<nlohmann/json.hpp>)
static size_t indexOf(std::string_view file,std::string_view path) {
    for(size_t i=0;i<std::size(options);++i)
        if(file==options[i].file && path==options[i].path) return i;
    throw std::logic_error("option missing");
}
static void persistence() {
    auto dir=fs::temp_directory_path()/("physics-menu-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    auto write=[&](char const* name,Json const& json) {
        std::ofstream out(dir/name,std::ios::binary);
        out<<json.dump();
        out.close();
        assert(out);
    };
    auto read=[&](char const* name) {return Json::parse(contents(dir/name));};
    write("mobs.json",{{"version",1},{"ragdolls",false},{"breakable",true},{"extra",{{"name","kept"}}}});
    write("config.json",{{"version",1},{"oceanPhysics",true},{"oceanParticles",true}});
    write("weather.json",{{"version",3}});
    write("projectiles.bin",Json::object());
    auto blocks=physics_pro::debris::config::defaults();
    blocks["input"]["grabKeyCode"]=71;
    blocks["client"]["unknown"]=42;
    write("block-debris.json",blocks);
    auto before=contents(dir/"mobs.json");
    std::vector<std::string> errors;
    auto report=[&](std::string_view file,char const*){errors.emplace_back(file);};
    Store store;
    store.open(dir,report);
    assert(errors==std::vector<std::string>{"weather.json"});
    errors.clear();
    auto mob=indexOf("mobs.json","/mobPhysicsType");
    auto block=indexOf("block-debris.json","/client/blockSettings/Physics Type");
    auto egg=indexOf("projectiles.json","/egg/impact");
    assert(store.fields[mob].visible && store.fields[mob].value==5);
    assert(store.fields[block].visible && store.fields[egg].value==1);
    assert(store.save(report)==0 && before==contents(dir/"mobs.json") && !fs::exists(dir/"projectiles.json"));
    store.fields[mob].value=6;
    store.fields[block].value=4;
    store.fields[egg].value=0;
    assert(store.save(report)==3 && errors.empty());
    auto saved=read("mobs.json");
    assert(saved["extra"]["name"]=="kept" && saved["mobPhysicsType"]==7 && saved.at("breakable")==true);
    blocks["client"]["blockSettings"]["Physics Type"]=5;
    assert(read("block-debris.json")==blocks && read("projectiles.json").at("egg").at("impact")==0);
    assert(store.save(report)==0);
    auto ocean=indexOf("config.json","/oceanPhysics");
    store.fields[ocean].value=0;
    write("config.json",{{"version",2},{"oceanPhysics",true}});
    assert(store.save(report)==0 && errors==std::vector<std::string>{"config.json"});
    assert(read("config.json").at("oceanPhysics")==true);
    errors.clear();
    store.fields[ocean].value=1;
    store.fields[mob].value=999;
    assert(store.save(report)==0 && errors==std::vector<std::string>{"mobs.json"} && read("mobs.json")==saved);
    Json rules={{"format","fABsPhysicsPro/mob-rules-v1"},{"mobs",{{"customizedMobs",Json::array()}}},
        {"animations",blocks.at("animations")},{"client",{{"mobRagdollLimit",16},{"jointBlood",1},
        {"jointBreakForce",1},{"mobSettings",{{"Physics Type",6},{"Lifetime",4},{"Lifetime Variance",3},{"Animation",-1}}}}}};
    write("mob-rules.json",rules);
    fs::remove(dir/"config.json");
    fs::remove(dir/"weather.json");
    fs::remove(dir/"projectiles.bin");
    errors.clear();
    store.open(dir,report);
    auto imported=indexOf("mob-rules.json","/client/mobSettings/Physics Type");
    assert(!store.fields[mob].visible && !store.fields[egg].visible && store.fields[imported].visible);
    assert(store.fields[imported].value==5 && errors.empty());
    store.fields[imported].value=2;
    assert(store.save(report)==1 && read("mobs.json")==saved);
    rules["client"]["mobSettings"]["Physics Type"]=2;
    assert(read("mob-rules.json")==rules);
    for(auto file:{"block-debris.json","mob-rules.json","mobs.json","projectiles.json"})
        fs::remove(dir/file);
    namespace db=physics_pro::dynamic_blocks;
    auto const path=dir/db::config::nativeFile;
    auto const range=indexOf("dynamic-blocks.json","/client/vineRange");
    assert(store.fields[range].visible && store.fields[range].value==32);
    assert(!fs::exists(path) && db::config::profile(path).rows.size()==69);
    store.fields[range].value=400;
    assert(store.save(report)==1 && db::config::profile(path).global.range==400);
    auto profile=read("dynamic-blocks.json");
    assert(profile.at(db::config::rowsKey).size()==69);
    profile["client"]["vinePhysics"]=false;
    profile[db::config::rowsKey]=Json::array();
    profile["extra"]="keep";
    write("dynamic-blocks.json",profile);
    store.open(dir,report);
    store.fields[range].value=20;
    assert(store.save(report)==1 && read("dynamic-blocks.json")["extra"]=="keep");
    auto off=db::config::profile(path);
    assert(!off.global.enabled && off.rows.empty());
    auto& editor=store.editor;
    editor.row.id="bad";
    editor.apply();
    assert(!editor.dirty && editor.draft.rows.empty());
    editor.row.id="example:reed";
    editor.row.partner="example:top";
    editor.row.noGravity=true;
    editor.row.scale.x=2.25;
    editor.apply();
    editor.choose(db::Type::Trapdoor);
    assert(editor.row.partner.empty() && editor.row.damping==8 && editor.row.collision);
    editor.row.id="example:hatch";
    editor.row.collision=false;
    editor.apply();
    editor.advance(true);
    assert(editor.row.id=="example:reed" && editor.row.noGravity);
    editor.row.scale.x=5;
    editor.load();
    assert(editor.row.scale.x==2.25);
    assert(store.save(report)==1 && !editor.dirty);
    auto edited=read("dynamic-blocks.json");
    edited[db::config::rowsKey][0]["keepMe"]=123;
    write("dynamic-blocks.json",edited);
    store.open(dir,report);
    assert(editor.draft.rows.size()==2 && !editor.draft.rows.back().collision);
    editor.advance(false);
    editor.remove();
    store.fields[range].value=40;
    assert(store.save(report)==1);
    auto after=read("dynamic-blocks.json");
    assert(after.at(db::config::rowsKey).size()==1 && after.at(db::config::rowsKey)[0].at("keepMe")==123);
    assert(!after.at("client").at("vinePhysics").get<bool>() && after.at("client").at("vineRange")==40);
    editor.reset();
    write("dynamic-blocks.json",profile);
    assert(store.save(report)==0 && editor.dirty && read("dynamic-blocks.json")==profile);
    fs::remove(path);
    assert(fs::remove(dir));
    std::cout<<"Menu persistence, rule priority and conflicts checked\n";
}
#endif

static void liveControls() {
    Changes update;
    physics_pro::ClientEffects state{};
    state.blocks=std::make_shared<physics_pro::debris::RuleBook>();
    for(size_t i=0;i<std::size(options);++i) {
        auto const& field=options[i];
        assert(!update.set(i,field.control.high+1));
        if(!live(i)) {
            assert(!update.set(i,field.control.initial));
            continue;
        }
        assert(update.set(i,field.control.low) && update.set(i,field.control.high));
        if(std::string_view(field.path)=="/fishingLineLength")assert(update.set(i,5.5));
    }
    assert(update.dirty.count()==std::size(bindings));
    update.apply(state);
    assert(state.fabric.fishingLineLength==5.5 && state.fabric.clothSmoothShading);
    assert(state.blocks->settings.main.mode==physics_pro::debris::Mode::Crumbled);
    assert(state.blocks->settings.range==512 && state.blocks->settings.maxObjects==30000);
    assert(state.weather.weatherRainParticleAmount==1000 && state.snow.snowTrackDistance==240);
    assert(state.oceanTessellationDistance==512 && state.liquidSettings.liquidComputeSoundVolume==2);
    assert(state.snow.snowQuality==0 && !state.renderSnow);
    state.blocks.reset();
    update.apply(state);
    std::cout<<update.dirty.count()<<" live control bindings checked\n";
}

}
int main() {
    schema();
    liveControls();
#if __has_include(<nlohmann/json.hpp>)
    persistence();
#endif
}
