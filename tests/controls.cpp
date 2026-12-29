#include "PhysicsBindings.h"
#include <cassert>
#include <cstring>
#include <iostream>
#if __has_include(<nlohmann/json.hpp>)
#include "PhysicsControlTab.h"
#include <chrono>
#endif

using namespace physics_pro::controls;

static void shortcutsTest() {
    Keys keys;
    assert(keys.valid() && !keys.code[Grab] && keys.code[Menu]==0x78 && !keys.code[Debug]);
    assert(!keys.choose(Grab,27) && !keys.choose(Grab,255) && !keys.choose(Grab,1));
    assert(!keys.choose(Grab,menuDefault) && !keys.choose(Count,'X'));
    assert(keys.choose(Grab,'G') && keys.choose(Debug,'V') && !keys.choose(Menu,'V'));
    assert(keys.code[Menu]==menuDefault && keys.code[Debug]=='V');
    assert(Keys(menuDefault).code[Menu]==0);
    Choices choices(Keys(0xba));
    auto text=choices.labels.c_str();
    for(size_t i=0;i<choices.codes.size();++i) {
        assert(*text && choices.index(choices.codes[i])==int64_t(i));
        text+=std::strlen(text)+1;
    }
    assert(!*text && choices.index(0xba) && choices.index(menuDefault) && !choices.index(27));
    Shortcuts input;
    input.bind(keys);
    assert(keys.code[Gui]==guiDefault && !Keys(guiDefault).code[Gui]);
    assert(!input.menuEvent(guiDefault,true,false,false));
    assert(!input.menuEvent(guiDefault,true,false,true));
    assert(!input.menuEvent(guiDefault,false,false,true));
    assert(input.menuEvent(guiDefault,true,false,true));
    assert(!input.menuEvent(guiDefault,true,false,true));
    assert(!input.menuEvent(guiDefault,false,false,true));
    assert(!input.menuEvent(guiDefault,true,true,true));
    assert(!keys.code[Toggle] && keys.choose(Toggle,'P') && !keys.choose(Toggle,guiDefault));
    input.bind(keys);
    input.event('P',true,false);
    assert(!input.poll(false).toggle && !input.poll(true).toggle);
    input.event('P',false,false);
    input.event('P',true,false);
    assert(input.poll(true).toggle);
    input.event('P',true,false);
    assert(!input.poll(true).toggle);
    input.event('P',false,false);
    input.event('P',true,false);
    input.event(27,true,false);
    assert(!input.poll(true).toggle);
    input.poll(false);
    input.event('V',true,false);
    assert(!input.poll(true).debug);
    input.event('V',true,false);
    assert(!input.poll(true).debug);
    input.event('V',false,false);
    input.event('V',true,false);
    input.event('V',false,false);
    assert(input.poll(true).debug && !input.poll(true).debug);
    input.event('V',true,true);
    assert(!input.poll(true).debug);
    input.event('V',false,false);
    input.event('V',true,false);
    input.event(27,true,false);
    assert(!input.poll(true).debug);
    input.event('V',false,false);
    input.event(menuDefault,true,false);
    assert(input.poll(true).menu);
    input.event(menuDefault,true,false);
    assert(!input.poll(true).menu);
    input.event(menuDefault,false,false);
    input.event(menuDefault,true,false);
    assert(!input.poll(false).menu && !input.poll(true).menu);
    input.event('V',true,false);
    assert(keys.choose(Debug,'J'));
    input.bind(keys);
    assert(!input.poll(true).debug);
    input.event('V',true,false);
    assert(!input.poll(true).debug);
    input.event('J',true,false);
    assert(input.poll(true).debug);
    input.event('J',true,false);
    assert(!input.poll(true).debug);
}
static void averageTest() {
    Average average;
    for(size_t i=1;i<=10;++i) {
        Sample frame{{1.,double(i),.1,.25},double(i)*2.,i,i*7,i==10};
        auto result=average.add(frame);
        assert(result.total==double(i+1) && result.ms[Debris]==double(i+1)*.5);
        assert(result.bodies==i && result.weather==i*7 && result.grabbing==(i==10));
    }
    assert(!average.count && average.add({}).total==0.);
}

#if __has_include(<nlohmann/json.hpp>)
static unsigned errors=0;
static void report(std::string_view,char const*) {++errors;}
static void profileTest() {
    namespace menu=physics_pro::menu;
    auto folder=fs::temp_directory_path()/("fpp-controls-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(folder));
    auto const block=folder/blockFile,file=folder/fileName;
    auto data=physics_pro::debris::config::defaults();
    data["input"]={{"extra",42},{"grabKeyCode",'G'+0}};
    std::ofstream(block,std::ios::binary)<<data.dump();
    menu::Store store;
    store.directory=folder;
    store.load(blockFile,false);
    Profile profile;
    profile.open(folder,Profile::grabCode(store),report);
    assert(profile.editable && profile.saved.code[Grab]=='G');
    profile.persist(store,report);
    assert(!fs::exists(file) && !errors);
    assert(profile.draft.choose(Grab,'H') && profile.draft.choose(Debug,'V'));
    assert(!profile.draft.choose(Gui,'H') && profile.draft.choose(Gui,'Z'));
    assert(!profile.draft.choose(Toggle,'Z') && profile.draft.choose(Toggle,'P'));
    profile.persist(store,report);
    auto updated=Json::parse(menu::contents(block));
    assert(!errors && updated["input"]["extra"]==42 && updated["input"]["grabKeyCode"]=='H'+0);
    assert(store.originals.at(blockFile)==menu::contents(block));
    auto controls=Json::parse(menu::contents(file));
    assert(controls.at(menuKey)==menuDefault && controls.at(debugKey)=='V'+0);
    assert(controls.at(guiKey)==int('Z'));
    assert(controls.at(toggleKey)==int('P'));
    controls["extra"]=true;
    std::ofstream(file,std::ios::binary)<<controls.dump();
    profile.open(folder,Profile::grabCode(store),report);
    assert(profile.draft.choose(Menu,0) && profile.draft.choose(Grab,menuDefault));
    assert(profile.draft.code[Toggle]=='P');
    profile.persist(store,report);
    assert(!errors && Json::parse(menu::contents(file)).at("extra")==true);
    profile.open(folder,Profile::grabCode(store),report);
    assert(profile.saved.code[Grab]==menuDefault && !profile.saved.code[Menu]);
    assert(profile.saved.code[Gui]=='Z');
    std::ofstream(file,std::ios::binary)<<"{}";
    std::ofstream(block,std::ios::binary)<<"{}";
    assert(profile.draft.choose(Debug,'Q') && profile.draft.choose(Grab,0));
    profile.persist(store,report);
    assert(errors==2 && menu::contents(file)=="{}" && menu::contents(block)=="{}");
    profile.open(folder,'G',report);
    assert(errors==3 && !profile.editable && !profile.saved.code[Menu]);
    controls[debugKey]=27;
    std::ofstream(file,std::ios::binary)<<controls.dump();
    profile.open(folder,'G',report);
    assert(errors==4 && !profile.editable && !profile.saved.code[Debug]);
    controls[debugKey]=int('G');
    std::ofstream(file,std::ios::binary)<<controls.dump();
    profile.open(folder,'G',report);
    assert(profile.editable && profile.saved.code[Grab]=='G' && !profile.saved.code[Debug]);
    // A saved F7, custom shortcut or explicit unbound setting survives the new default.
    for (int key : {0x76,0x78,int('Q'),0}) {
        Json stored={{"version",1},{menuKey,key}};
        std::ofstream(file,std::ios::binary)<<stored.dump();
        profile.open(folder,0,report);
        assert(profile.editable && profile.saved.code[Menu]==key);
        profile.persist(store,report);
        assert(menu::contents(file)==stored.dump());
    }
    for (auto field : {debugKey,guiKey,toggleKey}) {
        Json stored={{"version",1},{field,0x78}};
        std::ofstream(file,std::ios::binary)<<stored.dump();
        profile.open(folder,0,report);
        assert(profile.editable && !profile.saved.code[Menu]);
        auto action=field==debugKey?Debug:field==guiKey?Gui:Toggle;
        assert(profile.saved.code[action]==0x78);
    }
    assert(errors==4);
    assert(fs::remove(file) && fs::remove(block) && fs::remove(folder));
}
#endif

int main() {
    shortcutsTest();
    averageTest();
#if __has_include(<nlohmann/json.hpp>)
    profileTest();
    std::cout<<"Control persistence passed. ";
#endif
    std::cout<<"Shortcut and debug timing tests passed.\n";
}
