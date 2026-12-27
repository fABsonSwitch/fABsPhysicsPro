#include "DynamicBlockConfig.h"
#include <cassert>
#include <iostream>
using namespace physics_pro;
namespace db=dynamic_blocks;
namespace cfg=db::config;
using db::Type;
using cfg::Json;

template<class Task> static void reject(Task task) {
    bool threw=false;
    try {task();} catch(std::exception const&) {threw=true;}
    assert(threw);
}
static void defaultsAndEditor() {
    auto draft=db::defaults();
    db::Catalog active;
    active.apply(draft);
    assert(draft.rows.size()==69 && active.size()==74 && active.revision()==1 && !active.shadowedLinks());
    assert(active.global().range==32 && active.global().maxLoadedDynamicBlocks==20);
    int count[4]{};
    for(auto const& row:draft.rows) {
        ++count[int(row.type)];
        assert(active.find(row.id));
        assert(cfg::encode(cfg::decode(cfg::encode(row)))==cfg::encode(row));
    }
    assert(count[0]==15 && count[1]==21 && count[2]==21 && count[3]==12);
    assert(active.find("minecraft:kelp_plant")->partner=="minecraft:kelp");
    assert(active.canLink("minecraft:kelp_plant","minecraft:kelp"));
    assert(!active.canLink("minecraft:kelp","minecraft:vine"));
    assert(active.canLink("minecraft:oak_hanging_sign","minecraft:bamboo_hanging_sign"));
    assert(active.findBedrock("reeds")->stiffness==2300);
    assert(active.findBedrock("minecraft:double_plant",3)->id=="minecraft:large_fern");
    assert(active.findBedrock("seagrass",1)->id=="minecraft:tall_seagrass" && !active.findBedrock("seagrass",0));
    assert(!active.findBedrock("minecraft:chain") && active.findBedrock("chain",-1,{true})->scale.x==1.5);
    assert(!active.findBedrock("soul_lantern") && active.findBedrock("soul_lantern",-1,{false,true})->damping==40.);
    assert(active.findBedrock("minecraft:wooden_door")->type==Type::Door);
    assert(!active.findBedrock("oak_hanging_sign") &&
           active.findBedrock("oak_hanging_sign",-1,{false,true,false,0})->type==Type::HangingSign);
    assert(!active.findBedrock("other:reeds"));
    assert(active.find("minecraft:vine")->sideConnection && !db::newRule(Type::Vine).sideConnection);
    auto custom=db::newRule(Type::Vine);
    custom.id="pack:cables/chain";
    custom.partner="pack:lamp";
    draft.put(custom);
    assert(!active.find(custom.id));
    active.apply(draft);
    assert(active.findBedrock(custom.id)->partner=="pack:lamp" && active.find("pack:lamp")->partner==custom.id);
    custom.stiffness=98.;
    draft.put(custom);
    assert(draft.rows.size()==70 && active.find("pack:lamp")->stiffness==45.);
    db::Rule lamp;
    lamp.id="pack:lamp";
    draft.put(lamp);
    active.apply(draft);
    assert(active.shadowedLinks()==1 && active.find("pack:lamp")->stiffness==98.);
    assert(draft.erase(custom.id) && !draft.erase(custom.id));
    active.apply(draft);
    assert(active.find("pack:lamp")->partner.empty());
    auto const revision=active.revision();
    draft.rows.push_back(lamp);
    reject([&]{active.apply(draft);});
    assert(active.revision()==revision && active.find("pack:lamp"));
    draft.rows.pop_back();
    draft.global.enabled=false;
    draft.global.range=400;
    draft.resetMappings();
    assert(draft.global.range==400 && draft.rows.size()==69);
    active.apply(draft);
    assert(!active.find("minecraft:vine"));
    draft.rows.clear();
    draft.resetGlobals();
    active.apply(draft);
    assert(active.size()==0 && active.global().enabled);
}
struct Air {
    template<class Emit> bool visit(vines::Box,Emit) const {return true;}
};
static void runtime() {
    db::Catalog active;
    auto draft=db::defaults();
    active.apply(draft);
    auto edit=*active.find("minecraft:vine");
    edit.scale={10,9,.1};
    edit.bottomFixed=true;
    edit.noGravity=true;
    edit.linked=false;
    edit.stiffness=5000;
    edit.damping=.1;
    db::VineBinding view(edit);
    auto const planar=view.size({0,.5,.2}).times(view.rules.hitboxScale);
    // The flat axis is widened by .04, the others keep the mesh size.
    assert((planar-vines::Vec{.4,4.5,.02}).sq()<1.e-12);
    auto const geometry=view.size({.5,1,1}).times(view.rules.hitboxScale);
    assert((geometry-vines::Vec{5,9,.1}).sq()<1.e-12);
    reject([&]{(void)view.size({8,8,8});});
    vines::Chain cable,cut;
    assert(cable.initialize(std::array{view.segment({0,1,0},{.5,.5,.5},{1,1,1},2)},view.rules));
    assert(cable.hookPosition()->y==1.);
    assert(cable.detach({0,1,0},cut,{}) && cut.expired());
    db::VineBinding plant(*active.findBedrock("reeds"));
    plants::Chain reeds;
    auto p=plant.prepare(plants::Block{{1,0,0},plants::Kind::SugarCane});
    assert(reeds.initialize(std::array{p},plant.rules) && reeds.hookPosition()->y==0.);
    hardware::HingedLeaf leaf;
    auto door=*active.findBedrock("trapdoor");
    door.collision=false;
    door.stiffness=230;
    assert(leaf.initialize({},{hardware::Leaf::Trapdoor},{{0,0,0},{1,.1875,1}},door.leaf()));
    assert(!door.leaf().collision && leaf.motion().drive(0)->stiffness==230);
    assert(leaf.setOpen({},true));
    Air air;
    assert(leaf.advance(.05,air).steps==2);
    auto sign=*active.find("minecraft:oak_hanging_sign");
    sign.stiffness=112;
    sign.damping=65;
    hardware::Segment bottom{{0,0,0},hardware::Kind::Sign};
    auto top=bottom;top.cell.y=1;top.attached=true;
    hardware::Solver signs;
    assert(db::initializeSigns(signs,sign,std::array{bottom,top}));
    assert(signs.drive(0)->stiffness==10 && signs.drive(1)->stiffness==112 && signs.drive(1)->damping==65);
    assert(signs.advance(.05,air).steps==2);
    top.cell.y=5;
    assert(!db::initializeSigns(signs,sign,std::array{bottom,top}) && signs.size()==2);
    reject([&]{(void)sign.leaf();});
}
static void persistence() {
    auto native=cfg::document(db::defaults());
    assert(native==cfg::document(cfg::parse(native)));
    Json client=native.at("client");
    client["other"]={{"nested","keep me"}};
    Json blocks={{"other",7},{cfg::rowsKey,native.at(cfg::rowsKey)}};
    blocks[cfg::rowsKey][0]["extension"]=42;
    auto imported=cfg::fromJava(client,blocks);
    assert(!imported.at("client").contains("other"));
    auto plain=cfg::toJava(imported,client,blocks);
    assert(plain.client==client && plain.blocks==blocks);
    auto edited=cfg::parse(imported);
    edited.global.range=99;
    edited.rows.front().partner="custom:root";
    auto changed=cfg::toJava(cfg::document(edited),client,blocks);
    assert(changed.client.at("vineRange")==99. && changed.client.at("other")==client.at("other"));
    assert(changed.blocks.at("other")==7 && changed.blocks.at(cfg::rowsKey)[0].at("extension")==42);
    assert(changed.blocks.at(cfg::rowsKey)[0].at("Can link")=="custom:root");
    edited.rows.front().partner.clear();
    auto cleared=cfg::toJava(cfg::document(edited),changed.client,changed.blocks);
    assert(!cleared.blocks.at(cfg::rowsKey)[0].contains("Can link"));
    edited.rows.clear();
    assert(cfg::toJava(cfg::document(edited),client,blocks).blocks.at(cfg::rowsKey).empty());
    auto const minimal=cfg::decode({{"blockID","test:empty"},{"settingID",1}});
    assert(minimal.collision && minimal.linked && minimal.stiffness==1580 && minimal.scale.z==.85);
    Json const badRow={{"settingID",4},{"blockID","Bad Name"},{"Linked Physics",0},
        {"Hitbox scale x",0},{"Hitbox scale z",10.1},{"Stiffness",5001},{"Damping",.01},{"Can link","unqualified"}};
    for(auto const& [key,invalid]:badRow.items()) {
        auto rejected=native;
        rejected[cfg::rowsKey][0][key]=invalid;
        reject([&]{(void)cfg::parse(rejected);});
    }
    Json const badGlobal={{"vinePhysics",1},{"vineRange",19.9},{"maxLoadedDynamicBlocks",1.5},
        {"particleLifetimeVines",101},{"particleLifetimeVarianceVines",31}};
    for(auto const& [key,invalid]:badGlobal.items()) {
        auto rejected=native;
        rejected["client"][key]=invalid;
        reject([&]{(void)cfg::parse(rejected);});
    }
}
int main() {
    defaultsAndEditor();runtime();persistence();
    std::puts("Dynamic blocks editor, runtime conversion and persistence tests passed");
}
