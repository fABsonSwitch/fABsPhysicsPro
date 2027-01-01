#pragma once
#include "PlaybackState.h"
#include "RippleBridge.h"
#include <algorithm>
#include <optional>

namespace physics_pro::replay {
// Anchor the first simulation tick to the source timeline. The client level's
// daylight value and tick counter can both outlive an export or a rewind.
inline int oceanSeed(uint64_t tick) {return int(tick%24000);}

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
