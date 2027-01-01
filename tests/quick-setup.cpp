#include "QuickSetup.h"
#include <cassert>
#include <cstring>
#include <iostream>
#if __has_include(<nlohmann/json.hpp>)
#include "QuickSetupTab.h"
#include <chrono>
#endif

namespace {
using namespace physics_pro::menu;
namespace q=physics_pro::menu::quick;

void presets() {
    struct F {bool visible=true; double value=0;};
    std::array<F,q::count> fields{};
    for(size_t i=0;i<q::cards.size();++i) {
        auto const& c=q::cards[i];
        auto label=c.labels;
        for(int64_t choice=0;choice<=c.last;++choice) {
            assert(*label);
            label+=std::strlen(label)+1;
            q::Preview view{};
            assert(q::plan(fields,q::Topic(i),choice,view));
            bool any=false;
            for(size_t j=0;j<fields.size();++j) if(view[j]) {
                assert(options[j].control.accepts(*view[j]));
                any=true;
            }
            assert(any==(choice!=0));
        }
        assert(!*label);
        q::Draft invalid;
        assert(!invalid.choose(q::Topic(i),-1) && !invalid.choose(q::Topic(i),c.last+1));
    }
    q::Draft d;
    size_t changes=0;
    auto count=[&](size_t,double){++changes;};
    assert(!d.choose(q::Topic::Count,0) && d.confirm(fields,count) && changes==0);
    auto read=[&](char const* file,char const* path){
        auto i=q::index(file,path);
        assert(i<fields.size());
        return options[i].control.encode(fields[i].value);
    };
    d={};
    d.choose(q::Topic::Blocks,4);
    d.choose(q::Topic::Mobs,3);
    d.choose(q::Topic::Weather,2);
    d.choose(q::Topic::Ocean,3);
    d.choose(q::Topic::Snow,3);
    d.choose(q::Topic::Dynamic,2);
    d.choose(q::Topic::Smoke,4);
    d.choose(q::Topic::Liquids,2);
    auto liquid=q::index("liquids.json","/liquidPhysics");
    fields[liquid].visible=false;
    assert(!d.confirm(fields,count) && !d.finishPending && changes==0);
    fields[liquid].visible=true;
    assert(d.confirm(fields,count) && d.finishPending && changes);
    assert(read("block-debris.json","/client/blockSettings/Physics Type")==5);
    assert(read("block-debris.json","/client/blockSettings/Lifetime")==.9);
    assert(read("block-debris.json","/client/blockSettings/Lifetime Variance")==.3);
    assert(read("block-debris.json","/client/blockSettings/Scale")==.2);
    assert(read("mobs.json","/ragdolls")==1 && read("mob-rules.json","/client/mobSettings/Physics Type")==0);
    assert(read("mob-rules.json","/client/mobSettings/Lifetime Variance")==3);
    assert(read("weather.json","/weatherParticles")==1 && read("weather.json","/windPhysics")==1);
    assert(read("config.json","/oceanPhysics")==1 && read("ocean-detail.json","/oceanTessellation")==1);
    assert(read("snow.json","/snowPhysics")==1 && read("snow-render.json","/renderSnow")==1);
    assert(read("snow-shapes.json","/snowSmoothShading")==1 && read("snow-shapes.json","/snowType")==0);
    assert(read("dynamic-blocks.json","/client/vinePhysics")==1);
    assert(read("smoke.json","/smokeMode")==2 && fields[liquid].value==1);
    assert(read("fire.json","/fireVfx")==1 && read("fire.json","/mobFireVfx")==1);
    fields[q::index("fire.json","/fireSmokeParticles")].value=1;
    for(int choice=1;choice<=4;++choice) {
        d.choose(q::Topic::Smoke,choice);
        assert(d.confirm(fields,count));
        assert(read("fire.json","/fireVfx")==double(choice!=1) && read("fire.json","/mobFireVfx")==double(choice!=1));
        assert(read("fire.json","/fireSmokeParticles")==double(choice<3));
        assert(read("smoke.json","/smokeMode")==(choice>2?choice-2:0));
    }
    fields[q::index("mob-rules.json","/client/mobSettings/Physics Type")].visible=false;
    d.choose(q::Topic::Mobs,4);
    d.choose(q::Topic::Snow,2);
    assert(d.confirm(fields,count));
    assert(read("mobs.json","/mobPhysicsType")==2 && read("mob-rules.json","/client/mobSettings/Physics Type")==0);
    assert(read("snow-shapes.json","/snowSmoothShading")==0 && read("snow-shapes.json","/snowType")==1);
    d.choose(q::Topic::Mobs,1);
    assert(d.confirm(fields,count));
    assert(read("mobs.json","/ragdolls")==0 && read("mobs.json","/mobPhysicsType")==4);
}

#if __has_include(<nlohmann/json.hpp>)
struct Choice { Api::Get<int64_t> get;Api::Set<int64_t> set;void* data; };
struct Button { Api::Action run;void* data; };
std::map<std::string,Choice> choices;
std::map<std::string,Button> buttons;
int errors=0, changes=0;
void report(std::string_view,char const*) {++errors;}
void queue(size_t,double) {++changes;}
void persistence() {
    auto dir=fs::temp_directory_path()/("fpp-quick-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}
    } cleanup{dir};
    Store settings;
    q::Tab tab;
    std::mutex guard;
    auto open=[&](){
        settings.open(dir,report);
        tab.open(settings,guard,queue,report);
    };
    auto markerPath=dir/q::marker;
    auto smoke=dir/"smoke.json";
    auto dynamic=dir/"dynamic-blocks.json";
    Api api{};
    using T=Api::Text;
    api.addCategory=[](T,T,T){return 1;};
    api.addHeader=[](T,T){return 1;};
    api.addEnum=[](T,T id,T,T,T,Api::Get<int64_t> get,Api::Set<int64_t> set,void* p){
        choices[id]={get,set,p};
        return 1;
    };
    api.addButton=[](T,T id,T,T,Api::Action run,void* p){
        buttons[id]={run,p};
        return 1;
    };
    auto set=[](T id,int64_t value){auto c=choices.at(id); c.set(c.data,value);};
    auto get=[](T id){auto c=choices.at(id);return c.get(c.data);};
    auto click=[](T id){auto b=buttons.at(id);b.run(b.data);};
    open();
    assert(!errors && tab.add(api) && choices.contains("quick_smoke") && !choices.contains("quick_snow"));
    set("quick_smoke",4);
    set("quick_smoke",-1);
    assert(get("quick_smoke")==4 && settings.save(report)==0);
    tab.saved();
    assert(fs::is_empty(dir));
    click("quick_clear");
    assert(get("quick_smoke")==0);
    set("quick_smoke",3);
    for(int action : {1,2}) {
        set("quick_action",action);
        click("quick_cancel");
        assert(!get("quick_action") && get("quick_smoke")==3);
        set("quick_action",action);
        tab.saved();
        assert(!get("quick_action") && get("quick_smoke")==3 && fs::is_empty(dir));
        set("quick_action",action);
        set("quick_smoke",4);
        assert(!get("quick_action") && get("quick_smoke")==4 && !changes);
        set("quick_smoke",3);
    }
    set("quick_action",1);
    click("quick_confirm");
    assert(!get("quick_action") && !get("quick_smoke") && !changes && !fs::exists(markerPath));
    assert(settings.save(report)==0);
    tab.saved();
    assert(!fs::exists(smoke) && !fs::exists(dynamic) && fs::exists(markerPath));
    open();
    assert(tab.completion.done && tab.add(api));
    auto prior=contents(markerPath);
    set("quick_smoke",4);
    click("quick_confirm");
    assert(changes==1 && settings.save(report)==1);
    tab.saved();
    assert(Json::parse(contents(smoke)).at("smokeMode")=="VOLUMETRIC" && contents(markerPath)==prior);
    fs::remove(markerPath);
    open();
    assert(tab.add(api));
    set("quick_smoke",1);
    set("quick_dynamic",1);
    std::ofstream(smoke)<<"{}";
    click("quick_confirm");
    assert(errors==1 && changes==1 && !tab.draft.finishPending);
    assert(!fs::exists(dynamic) && contents(smoke)=="{}");
    open();
    assert(tab.add(api));
    set("quick_smoke",4);
    click("quick_confirm");
    std::ofstream(smoke)<<R"({"private":true})";
    assert(settings.save(report)==0);
    tab.saved();
    assert(errors==2 && !fs::exists(markerPath) && tab.draft.finishPending);
    open();
    assert(tab.add(api));
    click("quick_confirm");
    std::ofstream(markerPath)<<"external";
    tab.saved();
    assert(errors==3 && contents(markerPath)=="external");
    open();
    assert(errors==4 && !tab.add(api));
    std::ofstream(markerPath)<<R"({"version":1,"quickSetupProCompleteV2":false,"quickSetupNormalComplete":true,"keep":9})";
    open();
    assert(!tab.completion.done && tab.add(api));
    click("quick_confirm");
    tab.saved();
    open();
    assert(tab.completion.done && Json::parse(contents(markerPath))["keep"]==9 && errors==4);
    auto fire=dir/"fire.json";
    std::ofstream(fire)<<R"({"fireVfx":false,"mobFireVfx":false,"fireSmokeParticles":true,"custom":55})";
    std::ofstream(smoke)<<R"({"smokeMode":"OFF","custom":66})";
    open();
    assert(tab.add(api));
    set("quick_smoke",3);
    click("quick_confirm");
    assert(settings.save(report)==2 && errors==4);
    auto f=Json::parse(contents(fire)),s=Json::parse(contents(smoke));
    assert(f["fireVfx"]==true && f["mobFireVfx"]==true && f["fireSmokeParticles"]==false && f["custom"]==55);
    assert(s["smokeMode"]=="PIXELATED" && s["custom"]==66);
    std::cout<<"Menu callback and persistence tests passed\n";
}
#endif
}
int main(){
    presets();
    std::cout<<"Setup presets checked\n";
#if __has_include(<nlohmann/json.hpp>)
    persistence();
#endif
}
