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
        if(std::string_view(spec.path)=="/oceanRainDropParticles") assert(c.initial==1);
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
    assert(tabs.size()==16 && mobType.encode(5)==6 && mobType.encode(6)==7);
    size_t smokeCount=0;
    for(size_t i=0;i<std::size(options);++i) {
        auto const& option=options[i];
        if(std::string_view(option.file)!="smoke.json") continue;
        assert(!live(i));
        ++smokeCount;
        if(std::string_view(option.path)=="/smokeMode") {
            assert(option.control.kind==Kind::Choice && option.control.initial==1);
            assert(option.control.high+1==std::size(smokeModes));
        }
    }
    assert(smokeCount==31);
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

static void smokeSettings(fs::path const& dir) {
    auto const path=dir/"smoke.json";
    auto write=[&](Json const& json) {
        std::ofstream out(path,std::ios::binary);
        out<<json.dump();
        out.close();
        assert(out);
    };
    auto read=[&]{return Json::parse(contents(path));};
    std::vector<std::string> errors;
    auto report=[&](std::string_view file,char const*){errors.emplace_back(file);};
    Store store;
    store.open(dir,report);
    Json defaults={
        {"smokeMode","PIXELATED"},{"smokeInNether",false},{"smokeParticleLimit",6000},
        {"smokeDensity",.9},{"smokePhysicsRange",100},{"smokeFire",.3},{"smokeCampfire",.3},
        {"smokeBlaze",0},{"smokeOther",1},{"particleLifetimeSmoke",60},{"particleLifetimeVarianceSmoke",15},
        {"pixelSmokeDespawnTime",0},{"pixelSmokeDespawnTimeVariance",2.5},
        {"smokeColorRed",.56},{"smokeColorGreen",.56},{"smokeColorBlue",.56},
        {"smokeDenseColorRed",.364},{"smokeDenseColorGreen",.364},{"smokeDenseColorBlue",.364},
        {"smokeVolumeColorRed",.2},{"smokeVolumeColorGreen",.175},{"smokeVolumeColorBlue",.15},
        {"smokeVolumeFire",.25},{"smokeVolumeBaseScale",.85},{"smokeVolumeShadowStrength",.5},
        {"smokeVolumeShadow",true},{"smokeVolumeQuality2",2},{"particleLifetimeSmokeVolumetric",60},
        {"particleLifetimeVarianceSmokeVolumetric",15},{"particleDespawnTimeSmokeVolumetric",0},
        {"particleDespawnTimeVarianceSmokeVolumetric",2.5}
    };
    assert(errors.empty() && store.save(report)==0 && !fs::exists(path));
    auto mode=indexOf("smoke.json","/smokeMode");
    for(auto const& [key,value]:defaults.items()) {
        auto i=indexOf("smoke.json","/"+key);
        auto const& field=store.fields[i];
        assert(field.visible && !field.dirty() && field.value==options[i].control.initial);
        Json out=Json::object();
        edit(out,options[i],field.value);
        assert(out.at(key)==value);
    }
    store.fields[mode].value=0;
    assert(store.save(report)==1 && read().size()==1 && read().at("smokeMode")=="OFF");
    auto custom=read();
    custom["future"]={{"version",8}};
    custom["smokeVolumeQuality"]=1;
    write(custom);
    store.open(dir,report);
    assert(store.fields[mode].value==0 && store.fields[indexOf("smoke.json","/smokeVolumeQuality2")].value==2);
    for(auto const& [key,value]:defaults.items()) {
        auto i=indexOf("smoke.json","/"+key);
        auto const& c=options[i].control;
        store.fields[i].value=(c.initial==c.high ? c.low : c.high);
    }
    assert(store.save(report)==1 && read().at("smokeMode")=="VOLUMETRIC");
    store.open(dir,report);
    assert(errors.empty() && store.fields[mode].value==2);
    for(auto const& [key,value]:defaults.items()) {
        auto i=indexOf("smoke.json","/"+key);
        assert(store.fields[i].value!=options[i].control.initial);
        store.fields[i].value=options[i].control.initial;
    }
    custom.update(defaults);
    assert(store.save(report)==1 && read()==custom);
    assert(read().at("smokeParticleLimit").is_number_integer() && read().at("smokeVolumeQuality2").is_number_integer());
    for(auto const& invalid:std::vector<Json>{
            {{"smokeMode","UNKNOWN"}},{{"smokeMode",1}},{{"smokeParticleLimit",40001}},
            {{"smokeVolumeQuality2",1.5}},{{"smokeVolumeShadow",1}},{{"smokeVolumeColorBlue",2.01}},
            {{"future",std::string(262144,'x')}}}) {
        write(invalid);
        errors.clear();
        store.open(dir,report);
        assert(errors==std::vector<std::string>{"smoke.json"} && !store.fields[mode].visible);
        assert(store.save(report)==0 && fs::file_size(path)==invalid.dump().size());
    }
    fs::remove(path);
    std::cout<<"Smoke defaults, modes, sparse saves, reset and validation checked\n";
}

static void allSettings() {
    size_t checked=0;
    for(auto const& option:options) {
        auto const& c=option.control;
        assert(c.accepts(option.resetValue));
        if(std::string_view(option.path)=="/snowLOD2")
            assert(c.initial==4 && option.resetValue==1);
        else assert(option.resetValue==c.initial);
        Json data={{"unrelated",42}};
        auto verify=[&](double value) {
            edit(data,option,value);
            data=Json::parse(data.dump());
            assert(fieldValue(option,data)==value && data.at("unrelated")==42);
        };
        verify(c.initial);
        verify(c.low);
        verify(c.high);
        if(c.kind==Kind::Choice) for(double n=c.low+1;n<c.high;++n) verify(n);
        verify(option.resetValue);
        ++checked;
    }
    std::cout<<checked<<" settings checked through JSON encode, reload and reset\n";
}

static void liveRoundTrip() {
    physics_pro::ClientEffects state{};
    state.blocks=std::make_shared<physics_pro::debris::RuleBook>();
    std::set<size_t> checked;
    auto verify=[&](char const* file,char const* path,auto const& member) {
        auto const i=indexOf(file,path);
        assert(live(i) && checked.insert(i).second);
        auto const& spec=options[i];
        auto const& c=spec.control;
        for(double value:{c.low,c.high,c.initial,spec.resetValue}) {
            Json data=Json::object();
            edit(data,spec,value);
            auto const saved=fieldValue(spec,Json::parse(data.dump()));
            Changes update;
            assert(update.set(i,saved) && update.dirty.count()==1);
            update.apply(state);
            double const expected=c.encode(value);
            assert(std::abs(double(member)-expected)<=1.e-6*std::max(1.,std::abs(expected)));
        }
    };
#define CHECK_MEMBER(file,group,key) verify(file,"/" #key,state.group.key)
    CHECK_MEMBER("performance.json",performanceLimits,cpuThreads);
    CHECK_MEMBER("performance.json",performanceLimits,clothThreads);
    CHECK_MEMBER("performance.json",performanceLimits,cleanupOutsideRange);
    CHECK_MEMBER("performance.json",performanceLimits,collisionChecksPerBody);
    CHECK_MEMBER("performance.json",performanceLimits,weatherParticles);
    CHECK_MEMBER("performance.json",performanceLimits,weatherSpawnsPerTick);
    CHECK_MEMBER("performance.json",performanceLimits,activeBanners);
    CHECK_MEMBER("debris.json",debris,sprintingPhysicsParticles);
    CHECK_MEMBER("debris.json",debris,blockPhysicsRange);
    verify("config.json","/oceanParticles",state.oceanParticles);
    CHECK_MEMBER("water-effects.json",water,oceanParticleAlpha);
    CHECK_MEMBER("water-effects.json",water,oceanSplashVolumeNew);
    CHECK_MEMBER("water-effects.json",water,localSplashPack);
    verify("buoyancy.json","/oceanStickyEntities",state.oceanStickyEntities);
    verify("ocean-detail.json","/oceanTessellation",state.oceanTessellation);
    verify("ocean-detail.json","/oceanTessellationDistance",state.oceanTessellationDistance);
    verify("ocean-detail.json","/enhancedSeafoam",state.enhancedSeafoam);
    CHECK_MEMBER("surface.json",surface,oceanRipples);
    CHECK_MEMBER("surface.json",surface,oceanRainPuddleAmount);
    CHECK_MEMBER("surface.json",surface,oceanRainDropParticles);
    CHECK_MEMBER("surface.json",surface,rainSplashesPerTick);
    CHECK_MEMBER("surface.json",surface,particleRainOpacity);
    CHECK_MEMBER("surface.json",surface,particleSnowOpacity);
    CHECK_MEMBER("surface.json",surface,particleDustOpacity);
    CHECK_MEMBER("weather.json",weather,weatherRainParticleAmount);
    CHECK_MEMBER("weather.json",weather,weatherThunderParticleAmount);
    CHECK_MEMBER("weather.json",weather,extraParticlesPerTick);
    CHECK_MEMBER("weather.json",weather,windPhysics);
    CHECK_MEMBER("weather.json",weather,weatherClearStrength);
    CHECK_MEMBER("weather.json",weather,weatherRainStrength);
    CHECK_MEMBER("weather.json",weather,weatherThunderStrength);
    CHECK_MEMBER("snow.json",snow,snowTrackDistance);
    CHECK_MEMBER("snow.json",snow,snowTrackEntities);
    verify("wind-audio.json","/windVolume",state.windVolume);
    CHECK_MEMBER("liquids.json",liquidSettings,liquidComputeSoundVolume);
    CHECK_MEMBER("cloth.json",fabric,bannerPhysicsRange);
    CHECK_MEMBER("cloth.json",fabric,clothSmoothShading);
    CHECK_MEMBER("cloth.json",fabric,fishingLineLength);
    CHECK_MEMBER("cloth.json",fabric,leashPhysics);
    CHECK_MEMBER("cloth.json",fabric,leashLength);
#undef CHECK_MEMBER
    auto const& block=*state.blocks;
    verify("block-debris.json","/client/maxPhysicsObjects",block.settings.maxObjects);
    verify("block-debris.json","/client/playbackSpeed",block.settings.playback);
    verify("block-debris.json","/client/minecraftBlockBreakParticles",block.stockParticles);
    verify("block-debris.json","/client/crackPhysicsParticles",block.cracks);
    verify("block-debris.json","/client/serverBlockPhysicsParticles",block.serverParticles);
    verify("block-debris.json","/client/blockPhysicsRange",block.settings.range);
    verify("block-debris.json","/client/soundVolume",block.soundVolume);
    verify("block-debris.json","/client/blockSettings/Physics Type",block.settings.main.mode);
    verify("block-debris.json","/client/blockSettings/Lifetime",block.settings.main.lifetime);
    verify("block-debris.json","/client/blockSettings/Lifetime Variance",block.settings.main.variance);
    verify("block-debris.json","/client/blockSettings/Scale",block.settings.main.scale);
    assert(checked.size()==std::size(bindings));
    std::cout<<checked.size()<<" live destinations verified through JSON, application and reset\n";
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
    {
        Json legacy={{"version",1},{"nativePrecipitation",false},{"oceanRipples",true},
                     {"oceanRainPuddleAmount",.25},{"oceanRainDropParticles",false},
                     {"particleRainOpacity",.25},{"particleSnowOpacity",.5},{"particleDustOpacity",.75},{"extra",17}};
        write("surface.json",legacy);
        auto const original=contents(dir/"surface.json");
        auto const index=indexOf("surface.json","/rainSplashesPerTick");
        auto const splash=indexOf("surface.json","/oceanRainDropParticles");
        std::vector<std::string> issues;
        auto onError=[&](std::string_view file,char const*){issues.emplace_back(file);};
        Store upgraded;
        upgraded.open(dir,onError);
        assert(issues.empty() && upgraded.fields[index].visible && upgraded.fields[splash].value==0);
        assert(upgraded.fields[index].value==physics_pro::SurfaceConfig{}.rainSplashesPerTick);
        assert(upgraded.save(onError)==0 && contents(dir/"surface.json")==original);
        for(int value:{0,128,4}) {
            upgraded.fields[index].value=value;
            assert(upgraded.save(onError)==1);
            legacy["rainSplashesPerTick"]=value;
            assert(read("surface.json")==legacy);
            upgraded.open(dir,onError);
            assert(issues.empty() && upgraded.fields[index].value==value);
        }
        legacy.erase("oceanRipples");
        write("surface.json",legacy);
        upgraded.open(dir,onError);
        assert(issues==std::vector<std::string>{"surface.json"} && !upgraded.fields[index].visible);
        fs::remove(dir/"surface.json");
    }
    write("mobs.json",{{"version",1},{"ragdolls",false},{"breakable",true},{"extra",{{"name","kept"}}}});
    write("config.json",{{"version",1},{"oceanPhysics",true},{"oceanParticles",true}});
    write("ocean-detail.json",{{"version",1},{"oceanTessellation",true},{"oceanTessellationDistance",80}});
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
    auto foam=indexOf("ocean-detail.json","/enhancedSeafoam");
    assert(store.fields[foam].visible && store.fields[foam].value==1);
    assert(!read("ocean-detail.json").contains("enhancedSeafoam"));
    store.fields[foam].value=0;
    assert(store.save(report)==1 && errors.empty());
    auto detail=read("ocean-detail.json");
    assert(detail.at("enhancedSeafoam")==false && detail.at("oceanTessellationDistance")==80);
    fs::remove(dir/"ocean-detail.json");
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
    size_t importedFields=0;
    for(size_t i=0;i<std::size(options);++i) {
        auto const& spec=options[i];
        if(std::string_view(spec.file)=="mob-rules.json") {
            assert(store.fields[i].visible);
            ++importedFields;
        }
        if(std::string_view(spec.file)=="mobs.json") {
            auto const path=std::string_view(spec.path);
            bool const shared=path=="/ragdolls" || path=="/pvpServerCompatibility" || path=="/mobTriangleShader";
            assert(store.fields[i].visible==shared);
        }
    }
    assert(importedFields==6);
    auto imported=indexOf("mob-rules.json","/client/mobSettings/Physics Type");
    assert(!store.fields[mob].visible && !store.fields[egg].visible && store.fields[imported].visible);
    assert(store.fields[imported].value==5 && errors.empty());
    store.fields[imported].value=2;
    assert(store.save(report)==1 && read("mobs.json")==saved);
    rules["client"]["mobSettings"]["Physics Type"]=2;
    assert(read("mob-rules.json")==rules);
    auto pvp=indexOf("mobs.json","/pvpServerCompatibility");
    assert(store.fields[pvp].visible && !store.fields[pvp].value);
    store.fields[pvp].value=1;
    assert(store.save(report)==1 && read("mobs.json").at("pvpServerCompatibility")==true);
    store.open(dir,report);
    assert(store.fields[pvp].value==1 && read("mob-rules.json")==rules);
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
    smokeSettings(dir);
    errors.clear();
    auto const body=indexOf("fire.json","/firePhysicsRigidBodiesV2");
    auto const emission=indexOf("fire.json","/fireEmissionPower");
    auto const maxFire=indexOf("fire.json","/fireParticleLimit");
    store.open(dir,report);
    assert(!fs::exists(dir/"fire.json") && store.fields[body].value==1);
    assert(store.fields[maxFire].value==100000 && store.fields[emission].value==3);
    store.fields[body].value=0;
    assert(store.save(report)==1 && read("fire.json").at("firePhysicsRigidBodiesV2")==false);
    write("fire.json",{{"firePhysicsRigidBodiesV2",false},{"extra",17}});
    store.open(dir,report);
    store.fields[emission].value=6.25;
    assert(store.save(report)==1 && read("fire.json").at("extra")==17);
    assert(read("fire.json").at("fireEmissionPower")==6.25 && errors.empty());
    write("fire.json",{{"fireParticleLimit",0}});
    store.open(dir,report);
    assert(errors==std::vector<std::string>{"fire.json"} && !store.fields[maxFire].visible);
    fs::remove(dir/"fire.json");
    assert(fs::remove(dir));
    std::cout<<"Menu persistence, rule priority and conflicts checked\n";
}
#endif

static void liveControls() {
    Changes update;
    physics_pro::ClientEffects state{};
    assert(state.enhancedSeafoam);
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
        if(std::string_view(field.path)=="/enhancedSeafoam")assert(update.set(i,0));
    }
    assert(update.dirty.count()==std::size(bindings));
    update.apply(state);
    assert(state.fabric.fishingLineLength==5.5 && state.fabric.clothSmoothShading);
    assert(state.blocks->settings.main.mode==physics_pro::debris::Mode::Crumbled);
    assert(state.blocks->settings.range==512 && state.blocks->settings.maxObjects==30000);
    assert(state.weather.weatherRainParticleAmount==1000 && state.snow.snowTrackDistance==240);
    assert(state.oceanTessellationDistance==512 && state.liquidSettings.liquidComputeSoundVolume==2);
    assert(!state.enhancedSeafoam);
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
    allSettings();
    liveRoundTrip();
    persistence();
#endif
}
