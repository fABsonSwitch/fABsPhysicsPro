// Run in a fresh scratch directory with a local prepared library and its source packs.
#include "client/WaterLibrary.h"
#include <cassert>
#include <iostream>

using namespace physics_pro::water_library;
int main(int argc,char** argv) {
    assert(argc==4);
    fs::path root=argv[1],inputs=argv[2],library=argv[3];
    assert(!fs::exists(root));
    auto mod=root/"fABsPhysicsPro",arke=root/"arke",packs=arke/"shaderpacks";
    fs::create_directories(packs);
    fs::create_directories(mod/"config");
    fs::copy(library,mod/"water-library",fs::copy_options::recursive);
    auto index=Json::parse(read(library/"index.json"));
    std::string build=index.at("build");
    auto cfg=arke/"config.json";
    publish(arke/"manifest.json",R"({"version":"0.1.9"})");
    auto choose=[&](std::string name,bool enabled=true) {
        auto bytes=Json{{"shaderpack",name},{"enabled",enabled},{"shadowDistance",32},{"extra","preserve"}}.dump();
        publish(cfg,bytes,fs::exists(cfg)?read(cfg):"");
    };
    auto run=[&](){return selectPack(mod,build);};
    auto get=[&](){
        auto j=Json::parse(read(cfg));
        assert(j.at("shadowDistance")==32 && j.at("extra")=="preserve");
        return j.at("shaderpack").get<std::string>();
    };
    choose("unmatched.zip");
    publish(packs/"unmatched.zip","opaque");
    assert(run().empty() && !fs::exists(packs/slot));
    size_t count=0;
    for(auto const& file:fs::directory_iterator(inputs)) {
        if(file.path().extension()!=".zip") continue;
        auto raw=read(file.path(),zipLimit);
        auto key=digest(raw);
        if(!index.at("profiles").contains(key)) continue;
        auto original=std::to_string(count)+" renamed.zip";
        publish(packs/original,raw);
        choose(original,false);
        assert(run().empty() && get()==original);
        choose(original);
        assert(selectPack(mod,"new-build")=="Incompatible water library. Rebuild the library for new-build");
        assert(get()==original && read(packs/original,zipLimit)==raw);
        auto record=mod/"water-selection.json";
        auto hash=index.at("profiles").at(key).get<std::string>();
        auto pending=[&](std::string const& old){
            return Json{{"original",original},{"sha256",hash},{"previous",old}}.dump();
        };
        if(count==0) {
            publish(record,pending(""));
            assert(!fs::exists(packs/slot));
        }
        assert(run().starts_with("Advanced water for") && get()==slot);
        auto result=read(packs/slot,zipLimit);
        assert(digest(result)==index.at("profiles").at(key).get<std::string>());
        assert(run()=="Advanced water already selected");
        auto settled=read(record);
        auto obsolete=result+"old";
        // Simulate interruption either side of replacing the managed shader.
        publish(record,pending(digest(obsolete)),settled);
        publish(packs/slot,obsolete,result);
        assert(run().starts_with("Advanced water for"));
        assert(read(packs/slot,zipLimit)==result && read(record)==settled);
        publish(record,pending(digest(obsolete)),settled);
        assert(run()=="Advanced water already selected" && read(record)==settled);
        assert(selectPack(mod,"obsolete")=="Restored original shader" && get()==original);
        assert(run().starts_with("Advanced water for"));
        auto config=mod/"config"/"config.json";
        publish(config,R"({"oceanPhysics":false})",fs::exists(config)?read(config):"");
        assert(run()=="Restored original shader" && get()==original);
        publish(config,R"({"oceanPhysics":true})",read(config));
        assert(read(packs/original,zipLimit)==raw);
        ++count;
    }
    assert(count>0);
    auto valid=get();
    choose("../test.zip");
    try { run(); assert(false); } catch(std::runtime_error const&) {}
    assert(get()=="../test.zip");
    choose(valid);
    publish(packs/slot,"foreign",read(packs/slot,zipLimit));
    assert(run()=="Managed shader was modified" && read(packs/slot)=="foreign");
    std::cout<<count<<" original and adapted pairs passed selection, reuse, restore and collision checks\n";
}
