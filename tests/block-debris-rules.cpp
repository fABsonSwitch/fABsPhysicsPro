#include "BlockDebrisConfig.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro::debris;
namespace cfg=physics_pro::debris::config;
using cfg::Json;
static bool close(double a,double b){return std::abs(a-b)<1.e-6;}
template<class Operation> static void rejects(Operation action) {
    try {action();} catch(std::exception const&) {return;}
    assert(false);
}
static Json fixture() {
    Json parent={{"Physics Type",0},{"Lifetime",4.},{"Lifetime Variance",3.},{"Scale",1.},{"Animation",-1}};
    Json rule={{"identifier","minecraft:stone"},{"Physics Type",4},{"Lifetime",100.},
               {"Lifetime Variance",30.},{"Scale",8.},{"Animation",-1}};
    Json effect={{"identifier",5},{"Name","test"},{"Animation Curve",2},{"Despawn Speed",.5},
                 {"Type",1},{"Particle Spawn",Json::array()}};
    Json main={{"blockSettings",parent},{"blockPhysicsRange",96},{"playbackSpeed",1},
               {"maxPhysicsObjects",10000},{"minecraftBlockBreakParticles",false},{"crackPhysicsParticles",true},
               {"serverBlockPhysicsParticles",true},{"customizedGravities",Json::array({"minecraft:the_end",3,-4,5})},
               {"customizedBuoyancies",Json::array({"minecraft:the_nether",2,6,8})}};
    return {{"format",cfg::schema},{"client",main},{"blocks",{{"customizedBlocks",Json::array({rule})}}},
            {"animations",{{"customizedAnimations",Json::array({effect})}}}};
}
int main(int argc,char** argv) {
    auto defaults=cfg::parse(cfg::defaults());
    assert(defaults.settings.main.scale==.2);
    assert(close(defaults.duration("stone",0),.9) && close(defaults.duration("stone",1),1.2));
    auto previous=cfg::defaults();
    previous["client"]["blockSettings"]=fixture().at("client").at("blockSettings");
    // A player can deliberately restore the old settings after upgrading.
    assert(!cfg::upgradeUntouched(previous));
    previous.erase("fragmentDefaults");
    auto changed=previous;
    changed["client"]["blockSettings"]["Lifetime"]=2.;
    auto original=changed;
    assert(!cfg::upgradeUntouched(changed) && changed==original);
    auto custom=fixture();
    assert(!cfg::upgradeUntouched(custom) && custom==fixture());
    assert(cfg::upgradeUntouched(previous) && previous==cfg::defaults());
    assert(!cfg::upgradeUntouched(previous));
    World compactWorld;
    defaults.apply(compactWorld.config);
    Break block{{0,2,0},"minecraft:stone"};
    assert(compactWorld.spawn({&block,1},{}).spawned>1);
    for(auto const& shard:compactWorld.bodies()){
        assert(close(shard.size.x,.2) && close(shard.size.y,.2) && close(shard.size.z,.2));
        assert(shard.life>=.89999 && shard.life<=1.20001);
    }
    assert(defaults.grabKeyCode==0 && cfg::parse(fixture()).grabKeyCode==0);
    auto binding=fixture();
    binding["input"]=Json::object();
    assert(cfg::parse(binding).grabKeyCode==0);
    for(int code:{0,8,71,112,254}) {
        binding["input"]["grabKeyCode"]=code;
        assert(cfg::parse(binding).grabKeyCode==code);
    }
    for(auto const& code:Json::array({-1,1,6,7,27,255,0.5,"71",false,nullptr,
                                     std::numeric_limits<uint64_t>::max()})) {
        binding["input"]["grabKeyCode"]=code;
        rejects([&]{(void)cfg::parse(binding);});
    }
    binding["input"]=71;
    rejects([&]{(void)cfg::parse(binding);});
    assert(defaults.soundVolume==1 && cfg::parse(fixture()).soundVolume==1);
    auto sound=fixture();
    for(double volume:{0.,.01,.75,1.,2.}) {
        sound["client"]["soundVolume"]=volume;
        assert(close(cfg::parse(sound).soundVolume,volume));
    }
    for(double volume:{-1.,2.01}) {
        sound["client"]["soundVolume"]=volume;
        rejects([&]{(void)cfg::parse(sound);});
    }
    assert(defaults.animations.size()==7 && defaults.blocks.empty() && defaults.settings.range==96);
    for(auto const& dim:defaults.settings.dimension) assert(dim.gravity.y==-9.81 && dim.buoyancy.y==2.);
    auto value=fixture();
    auto rules=cfg::parse(value);
    Settings settings;
    settings.enabled=false;rules.apply(settings);
    assert(!settings.enabled);
    assert(settings.dimension[2].gravity.y==-4 && settings.dimension[0].gravity.y==-9.81);
    assert(settings.dimension[1].buoyancy.z==8 && settings.dimension[2].buoyancy.y==2);
    assert(close(rules.duration("stone",.25),4.75) && close(rules.duration("mod:missing",1.),7));
    assert(close(rules.visual("stone",.25).scale,.5));
    assert(close(progress(Curve::Linear,.5f),.5));
    assert(close(progress(Curve::EaseIn,.5f),.8375));
    assert(close(progress(Curve::EaseOut,.5f),.185));
    assert(close(progress(Curve::Bounce,.5f),.875));
    assert(close(progress(Curve::Elastic,.1f),1.25));
    assert(close(progress(Curve::InBounce,.5f),.234375));
    auto bounce=sample({Curve::Bounce,1,Despawn::ShrinkAndVanish},.8f);
    assert(close(bounce.alpha,1.) && close(bounce.scale,1.28));
    assert(sample({Curve::Linear,0,Despawn::Vanish},.01f).alpha==1.);
    assert(sample({Curve::Linear,0,Despawn::Vanish},0).alpha==0.);
    auto& list=value["blocks"]["customizedBlocks"];
    auto special=list.front();
    special["Animation"]=5;special["Scale"]=.5;special["Lifetime"]=.2;
    special["Lifetime Variance"]=0;special["Physics Type"]=2;
    list.push_back(special);
    value["aliases"]={{"minecraft:alias","minecraft:stone"}};
    rules=cfg::parse(value);
    assert(rules.blocks.size()==1 && rules.lookup("alias").rule.mode==Mode::Particles);
    assert(close(rules.duration("alias",.9),.5));
    {
        auto mapped=rules;
        mapped.blocks["minecraft:bricks"]=rules.lookup("stone");
        assert(mapped.lookup("brick_block").rule.mode==Mode::Particles);
        assert(mapped.lookupName("other:brick_block")=="other:brick_block");
        mapped.blocks["minecraft:brick_block"]={};
        assert(mapped.lookupName("brick_block")=="minecraft:brick_block");
        mapped.aliases["minecraft:brick_block"]="minecraft:stone";
        assert(mapped.lookupName("brick_block")=="minecraft:stone");
    }
    auto vanish=rules.visual("alias",.25);
    assert(close(vanish.scale,1.) && close(vanish.alpha,.185));
    World world;
    rules.apply(world.config);
    Break e{{0,1,0},"minecraft:stone"};
    rules(e);
    assert(world.spawn({&e,1},{}).spawned==64);
    for(auto const& b:world.bodies()) assert(b.size.x>=.035 && b.size.x<=.065 && b.duration==.5);
    value["client"]["blockSettings"]["Animation"]=5;
    list.back()["Animation"]=9999;
    assert(cfg::parse(value).animationId("stone")==5);
    Json const invalids={{"Lifetime",101},{"Lifetime Variance",-1},{"Scale",.049},
        {"Physics Type",6},{"Animation",.25},{"identifier","file:../A"}};
    for(auto const& [key,invalid]:invalids.items()) {
        auto bad=value;
        bad["blocks"]["customizedBlocks"][0][key]=invalid;
        rejects([&]{(void)cfg::parse(bad);});
    }
    auto bad=value;
    bad["client"]["blockPhysicsRange"]=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{(void)cfg::parse(bad);});
    bad=value;bad["client"]["customizedGravities"].push_back(0);
    rejects([&]{(void)cfg::parse(bad);});
    bad=value;bad["animations"]["customizedAnimations"][0]["Animation Curve"]=6;
    rejects([&]{(void)cfg::parse(bad);});
    bad=value;bad["client"]["blockSettings"]["Physics Type"]=4;
    rejects([&]{(void)cfg::parse(bad);});
    if(argc==3) {
        cfg::Path source=argv[1],test=argv[2],native=test/"native",exported=test/"java";
        cfg::fresh(test);
        auto clean=test/cfg::nativeName;
        auto first=cfg::loadOrCreate(clean);
        assert(first.grabKeyCode==0 && cfg::read(clean)==cfg::defaults());
        assert(!std::filesystem::exists(test/"collapse.json"));
        auto broken=test/"invalid.json";
        cfg::save(broken,Json::object());
        rejects([&]{(void)cfg::loadOrCreate(broken);});
        assert(cfg::read(broken)==Json::object());
        cfg::importJava(source,native);
        auto path=native/cfg::nativeName;
        auto actual=cfg::loadOrCreate(path);
        assert(actual.grabKeyCode==0);
        assert(close(actual.soundVolume,cfg::read(source/cfg::clientName).value("soundVolume",1.)));
        cfg::exportJava(path,source,exported);
        for(auto name:{cfg::clientName,cfg::blocksName,cfg::animationsName})
            assert(cfg::read(source/name)==cfg::read(exported/name));
        rejects([&]{cfg::importJava(source,native);});
        rejects([&]{cfg::exportJava(path,source,exported);});
        std::cout<<actual.blocks.size()<<" rows, "<<actual.animations.size()<<" animations, "
                 <<actual.settings.range<<" range, all three Java files equivalent after round trip\n";
    }
    std::cout<<"Block override, inheritance, alias, curve, duplicate and validation checks passed\n";
}
