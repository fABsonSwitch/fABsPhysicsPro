// Run with a new scratch directory and the eight intact release shader ZIPs.
#include "client/OceanSelection.h"
#include <cassert>
#include <iostream>

using namespace physics_pro;
using namespace physics_pro::water_library;
using namespace std::chrono_literals;

int main(int argc,char** argv) {
    assert(argc==3);
    fs::path root=argv[1],assets=argv[2];
    assert(!fs::exists(root));
    auto mod=root/"fABsPhysicsPro",arke=root/"arke",packs=arke/"shaderpacks",config=arke/"config.json";
    fs::create_directories(mod);
    OceanSelection monitor;
    ExportedOcean ocean;
    ocean.waves.height=1.5f;
    std::chrono::steady_clock::time_point now{};
    auto poll=[&] {
        auto change=monitor.poll(mod,ocean,now);
        assert(ocean.waves.height==1.5f);
        assert(!monitor.poll(mod,ocean,now+999ms).report);
        now+=1s;
        return change;
    };
    auto write=[&](std::string const& text) {
        publish(config,text,fs::exists(config)?read(config):"");
    };
    auto choose=[&](std::string const& name,bool enabled=true) {
        write(Json{{"enabled",enabled},{"shaderpack",name}}.dump());
    };
    assert(poll().report && !monitor.active() && !fs::exists(arke));
    fs::create_directories(packs);
    choose("");
    assert(poll().report && !monitor.active());
    choose("missing.zip");
    assert(poll().report && !monitor.active());
    choose("../outside.zip");
    assert(poll().report && !monitor.active());
    size_t count=0;
    for(auto const& entry:fs::directory_iterator(assets)) {
        auto name=entry.path().filename().string();
        if(!name.ends_with("_3LR_Physics_Pro.zip")) continue;
        fs::copy_file(entry.path(),packs/name);
        choose(name);
        auto change=poll();
        assert(change.report && change.reset && change.remesh);
        assert(monitor.active() && monitor.name()==name && ocean.tickClock && ocean.fftSide==256);
        assert(ocean.controls && ocean.pauseSignal && ocean.phaseSignal && ocean.windHeading && ocean.relay);
        assert(ocean.triangles==name.starts_with("Bliss_") && ocean.liquid==ocean.triangles);
        assert(!poll().report);
        ++count;
    }
    assert(count==8);
    auto valid=read(config);
    write("{");
    assert(!poll().reset && monitor.active());
    write(valid);
    assert(!poll().reset && monitor.active());
    choose("plain.zip");
    publish(packs/"plain.zip","ordinary");
    assert(!poll().reset && monitor.active());
    auto off=poll();
    assert(off.remesh && off.reset && !monitor.active() && !ocean.tickClock && !ocean.fftSide);
    auto renamed=packs/"custom.ZIP";
    fs::copy_file(packs/"Bliss_3LR_Physics_Pro.zip",renamed);
    choose("custom.ZIP");
    assert(poll().remesh && monitor.active());
    auto original=read(config);
    // A stale generated library must not take ownership of a direct pack.
    fs::create_directories(mod/"water-library");
    publish(arke/"manifest.json",R"({"version":"0.1.9"})");
    publish(mod/"water-library"/"index.json",R"({"version":1,"build":"obsolete"})");
    assert(selectPack(mod,"1.0.0").empty() && read(config)==original && !fs::exists(packs/slot));
    fs::copy_file(packs/"Photon_3LR_Physics_Pro.zip",renamed,fs::copy_options::overwrite_existing);
    auto sameName=poll();
    assert(sameName.reset && !sameName.remesh && !ocean.liquid);
    choose("custom.ZIP",false);
    assert(poll().remesh && !monitor.active() && !poll().report);
    std::cout<<"Passed fresh selection, eight release packs, switches, tag changes, recovery, removal and disable\n";
}
