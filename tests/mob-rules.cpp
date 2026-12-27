#include "MobRules.h"
#include <cassert>
#include <cstdio>
#if __has_include(<nlohmann/json.hpp>)
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#define FPP_RULES_TEST_JSON
#endif

namespace rg=physics_pro::ragdoll;
namespace rules=rg::rules;
using rules::Book;
using rules::Layer;

static void lookup() {
    Book b;
    assert(b.valid() && b.limit==16);
    for(unsigned mode=0;mode<=7;++mode) {
        assert(b.set("minecraft:husk",{mode}));
        auto c=b.lookup("minecraft:husk");
        assert(c.type==(mode==5?0:mode));
        assert(c.enabled()==(mode!=4) && c.fractures()==(mode==2 || mode==3));
        assert(c.loose()==(mode>=1 && mode<=3));
        assert(c.articulated()==(c.type==0 || mode==6 || mode==7));
        assert(c.effectiveType(false)==(c.articulated()?1:c.type));
        if(c.articulated()) assert(unsigned(c.settings.mode)==c.type);
    }
    b.main={4,5.,1.,1};
    assert(!b.lookup("minecraft:cow").enabled());
    assert(b.lookup("minecraft:husk").type==7);
    assert(b.set("mod:custom",{5,100.,0.}));
    assert(!b.lookup("mod:custom").enabled());
    b.main.type=6;
    auto choice=b.lookup("mod:custom");
    assert(choice.settings.lifetime==5. && choice.settings.variance==0. && !choice.family);
    assert(*choice.duration(.9f)==5.f && choice.type==6);
    assert(b.setFamily("mod:custom",rg::roles::Family::Spider));
    assert(b.lookup("mod:custom").family==rg::roles::Family::Spider);
    assert(!b.lookup("mod:husk").family && b.lookup("minecraft:husk").family==rg::roles::Family::Humanoid);
    assert(!b.set("invalid id",{}) && !b.set("minecraft:bad",{8}) && !b.set("minecraft:bad",{0,-1.}));
    assert(!b.lookup("cow").enabled() && !b.lookup("minecraft:Bad").enabled());
    b.enabled=false;
    assert(!b.lookup("minecraft:husk").enabled() && !b.lookup("minecraft:husk").duration(.25f));
    b.enabled=true;
    b.resetOverrides();
    assert(b.lookup("minecraft:husk").type==6);
    b.main.type=5;
    assert(!b.valid() && !b.lookup("minecraft:player").enabled());
}

static void curves() {
    using namespace physics_pro::debris;
    Book b;
    b.main.animation=3;
    assert(b.setAnimation(3,{Curve::Linear,.25f,Despawn::Vanish}));
    assert(b.setAnimation(8,{Curve::Bounce,.6f,Despawn::ShrinkAndVanish}));
    assert(!b.setAnimation(-1,{}));
    assert(b.set("minecraft:pig",{2,0.,0.,33}));
    auto c=b.lookup("minecraft:pig");
    assert(*c.duration(0.f)==.25f && c.appearance(.125f).alpha==.5f && c.appearance(.125f).scale==1.f);
    assert(b.set("minecraft:pig",{5,0.,0.,8}));
    c=b.lookup("minecraft:pig");
    assert(*c.duration(0.f)==.6f && c.curve==Curve::Bounce);
    assert(c.appearance(.3f).scale==.875f && c.appearance(.3f).alpha==.875f);
    b.main.animation=10001;
    assert(b.lookup("minecraft:zombie").animation.speed==.5f);
}

static void equipmentAndLimit() {
    for(auto l:{Layer::Base,Layer::SkinOverlay,Layer::Other,Layer::SimpleEquipment}) assert(rules::keep(l));
    for(auto l:{Layer::HumanoidArmor,Layer::CustomHead,Layer::Wings,Layer::ItemInHand,Layer::Arrow,
                Layer::Deadmau5Ears,Layer::Cape,Layer::SpinAttackEffect,Layer::ParrotOnShoulder,
                Layer::BeeStinger}) assert(!rules::keep(l));
    assert(!rules::keep(Layer::SimpleEquipment,true));
    std::array<float,19> times;
    times.fill(4.f);
    auto project=[&](float& t) {return rules::Resident{&t==times.data()?nullptr:&t,{.25f}};};
    assert(rules::fadeExcess(times,16,project)==2);
    assert(times[0]==4.f && times[1]==.25f && times[2]==.25f && times[3]==4.f);
    assert(!rules::fadeExcess(times,16,project));
    // Java's second pass consumes an already fading head entry.
    assert(!rules::fadeExcess(times,15,project) && times[3]==4.f);
    assert(rules::fadeExcess(times,13,project)==1 && times[3]==.25f);
    assert(!rules::fadeExcess(times,0,project));
}

#ifdef FPP_RULES_TEST_JSON
using Json=nlohmann::json;
static void readSettings() {
    Json rule={{"Physics Type",0},{"Lifetime",4},{"Lifetime Variance",3},{"Animation",-1}};
    Json client={{"mobSettings",rule},{"jointBreakForce",.75},{"jointBlood",2},{"mobRagdollLimit",12}};
    Json mobs={{"customizedMobs",Json::array()}};
    Json animations={{"customizedAnimations",Json::array({
        {{"identifier",55},{"Animation Curve",0},{"Despawn Speed",.8},{"Type",2}}
    })}};
    rule["identifier"]="minecraft:creeper";
    rule["Physics Type"]=4;
    mobs["customizedMobs"].push_back(rule);
    rule["Physics Type"]=7;
    rule["Animation"]=55;
    mobs["customizedMobs"].push_back(rule);
    auto b=rules::fromJava(client,mobs,animations);
    assert(b && b->limit==12 && b->lookup("minecraft:creeper").animation.speed==.8f);
    auto c=b->lookup("minecraft:creeper");
    assert(c.type==7 && c.settings.jointBreakForce==.75f && c.settings.jointBlood==2.f);
    client["mobSettings"]["Lifetime"]=true;
    assert(!rules::fromJava(client,mobs,animations));
    client["mobSettings"]["Lifetime"]=4;
    client["mobRagdollLimit"]=257;
    assert(!rules::fromJava(client,mobs,animations));
    client["mobRagdollLimit"]=16;
    mobs["customizedMobs"][0]["Physics Type"]=1.5;
    assert(!rules::fromJava(client,mobs,animations));
}
static void profile(std::filesystem::path const& dir) {
    auto load=[&](char const* name) {
        std::ifstream input(dir/name);
        return Json::parse(input);
    };
    auto b=rules::fromJava(load("physics_client_config.json"),load("physics_mobs_client_config.json"),
                           load("physics_animations_client_config.json"));
    assert(b && b->valid());
    std::printf("Java settings parsed, main type %u, limit %u\n",b->main.type,b->limit);
}
#endif
int main(int argc,char** argv) {
    lookup();curves();equipmentAndLimit();
    float life=2.f;
    for(int n=0;n<39;++n) life=rg::policy::tick(life,.05);
    rg::policy::Animation fade{1.f,rg::policy::AnimationType::ShrinkAndVanish};
    assert(rg::policy::appearance(life,fade).drawable());
    assert(!rg::policy::appearance(rg::policy::tick(life,.05),fade).drawable());
#ifdef FPP_RULES_TEST_JSON
    readSettings();
    if(argc==2) profile(argv[1]);
#else
    (void)argc;(void)argv;
#endif
    std::puts("mob rules passed: modes, sentinels, model provenance, equipment, curves and oldest-first limits");
}
