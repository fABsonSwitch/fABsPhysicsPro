#pragma once
#include "PlaybackState.h"
#include "RippleBridge.h"
#include "FftOcean.h"
#include "OceanPackets.h"
#include <algorithm>
#include <array>
#include <optional>

namespace physics_pro::replay {
// Anchor the first simulation tick to the source timeline. The client level's
// daylight value and tick counter can both outlive an export or a rewind.
inline int oceanSeed(uint64_t tick) {return int(tick%24000);}

// Playback jumps do not replay every client tick. Retain the actual wind-up
// of the ocean over recent ticks instead of reseeding from daylight on a seek.
class WaveHistory {
    struct Entry {int64_t tick=-1; fft::Clock value;};
    std::array<Entry,4096> history{};
    uintptr_t level{};
    int dimension{};
    ocean_packets::Controls controls{};
public:
    void clear() {level=0;}
    fft::Clock at(uintptr_t world,int dim,int64_t tick,ocean_packets::Controls waves,float storm,
                  bool preview=false) {
        if(tick<0 || !world || !std::isfinite(storm))return {};
        if(level!=world || dimension!=dim || controls!=waves) {
            history.fill({});
            level=world;dimension=dim;controls=waves;
        }
        auto& entry=history[size_t(tick)%history.size()];
        if(entry.tick==tick)return entry.value;
        // Normal play hits the predecessor on the first probe. On an unseen
        // jump simulate at most 128 steps with the destination's weather.
        fft::Clock clock;
        auto base=tick;
        bool found=false;
        while(base>0 && tick-base<128) {
            --base;
            auto const& saved=history[size_t(base)%history.size()];
            if(saved.tick==base) {clock=saved.value;found=true;break;}
        }
        for(auto i=base;i<tick;++i)clock.advance(.05,storm,waves.speed);
        // After 128 steps the wind-up has converged. Extrapolate only when
        // there was no recorded predecessor. Never wrap at a daylight boundary.
        if(!found && base>0)
            clock.seconds+=double(base)*.05*clock.speed*double(.77f)*std::max(0.f,waves.speed);
        // A paused preview may use approximate weather. Don't let it replace
        // the actual clock once the clip plays through this tick.
        if(!preview)entry={tick,clock};
        return clock;
    }
};

struct OceanSample {
    uint64_t generation;
    int64_t tick;
    double seconds,rate;
    bool enhanced;

    std::optional<ripple::Marker> signal(PlaybackState const& state,float partial) const {
        if(!(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE) || (state.flags&PLAYBACK_STATE_CATCHING_UP) ||
           generation!=state.seekGeneration || tick<0 || !std::isfinite(rate) || rate<0.)return {};
        auto const fraction=(state.flags&PLAYBACK_STATE_HAS_TICK_ALPHA)?state.tickAlpha:
                            (editorPaused(state.flags)?0.f:partial);
        if(!(fraction>=0 && fraction<=1))return {};
        // Allow a render to straddle the current client tick, but never
        // extrapolate through a discontinuity in the replay timeline.
        double const dt=double(state.currentTick)-double(tick)+double(fraction);
        if(dt< -1. || dt>2.)return {};
        auto p=ripple::phaseMarker(std::max(0.,seconds+dt*rate),enhanced);
        if(p)p->a=(enhanced?255.f:254.f)/255.f;
        return p;
    }
};
}
