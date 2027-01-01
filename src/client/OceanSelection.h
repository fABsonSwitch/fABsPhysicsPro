#pragma once
#include "client/WaterLibrary.h"
#include <chrono>

namespace physics_pro {
struct OceanChange {
    bool report{}, reset{}, remesh{};
};

// Runs at enable and on the client level tick, never on tessellation workers.
// Arke owns the files. Follow only its explicit selection, never a directory
// scan or an old managed-library receipt.
class OceanSelection {
    using Clock=std::chrono::steady_clock;
    enum class State { Initial, Waiting, Disabled, Empty, Invalid, Missing, Untagged, Active };
    struct Choice {
        State state{State::Initial};
        std::string name{};
        ExportedOcean pack{};
        bool active() const {return state==State::Active;}
        bool operator==(Choice const& other) const {
            auto const& p=other.pack;
            return state==other.state && name==other.name &&
                pack.tickClock==p.tickClock && pack.originX==p.originX && pack.originZ==p.originZ &&
                pack.fftSide==p.fftSide && pack.heading==p.heading &&
                pack.ripples==p.ripples && pack.relay==p.relay && pack.liquid==p.liquid &&
                pack.windHeading==p.windHeading && pack.triangles==p.triangles &&
                pack.phaseSignal==p.phaseSignal && pack.pauseSignal==p.pauseSignal && pack.controls==p.controls &&
                pack.replayClock==p.replayClock;
        }
    } current;
    Clock::time_point next{};
    bool retry{};

    static Choice readSelection(std::filesystem::path const& directory) {
        using namespace water_library;
        try {
            auto arke=directory.parent_path()/"arke";
            auto path=arke/"config.json";
            if(!fs::exists(path)) return {State::Waiting};
            auto data=Json::parse(read(path));
            if(!data.at("enabled").get<bool>()) return {State::Disabled};
            auto name=data.at("shaderpack").get<std::string>();
            if(name.empty()) return {State::Empty};
            auto file=arke/"shaderpacks"/zipName(name);
            if(!fs::is_regular_file(file)) return {State::Missing,name};
            Choice choice{State::Active,name};
            if(!tagged(file,choice.pack)) choice.state=State::Untagged;
            return choice;
        } catch(std::exception const&) {
            return {State::Invalid};
        }
    }

public:
    bool active() const {return current.active();}
    std::string const& name() const {return current.name;}
    char const* reason() const {
        switch(current.state) {
        case State::Waiting: return "waiting for mods/arke/config.json";
        case State::Disabled: return "Arke is disabled";
        case State::Empty: return "no shader selected in Arke";
        case State::Missing: return "selected ZIP missing from mods/arke/shaderpacks";
        case State::Untagged: return "selected ZIP has no compatible Physics Pro water tag";
        default: return "cannot read the selected ZIP or Arke config (expected enabled and shaderpack)";
        }
    }

    OceanChange poll(std::filesystem::path const& directory,ExportedOcean& pack,Clock::time_point now) {
        if(current.state!=State::Initial && now<next) return {};
        next=now+std::chrono::seconds(1);
        auto found=readSelection(directory);
        // A config rewrite or pack replacement can span an observation.
        // Confirm a failed read once before invalidating loaded terrain.
        bool transient=found.state==State::Waiting || found.state==State::Invalid ||
                       found.state==State::Missing || found.state==State::Untagged;
        if(active() && transient && !retry) {
            retry=true;
            return {};
        }
        retry=false;
        if(found==current) return {};
        bool reset=active() || found.active();
        bool remesh=active()!=found.active() || (active() && found.name!=current.name) || found.pack.tickClock!=current.pack.tickClock;
        current=std::move(found);
        auto waves=pack.waves;
        pack=current.pack;
        pack.waves=waves;
        return {true,reset,remesh};
    }
};

OceanChange refreshOceanTerrain(ExportedOcean& ocean);
}
