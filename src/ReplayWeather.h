#pragma once
#include "PlaybackState.h"
#include <random>

namespace physics_pro::replay {
using WeatherUnit=float(*)();

// Level ticks continue to advance across two renders of the same replay.
// Wind and precipitation must sample the same point on the replay timeline.
inline uint64_t weatherTick(PlaybackState const& state,uint64_t worldTick) {
    if(!(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE)) return worldTick;
    return state.currentTick>0?static_cast<uint64_t>(state.currentTick):0;
}

// Only the replay weather simulation uses this stream. Its first sample at a
// tick must not depend on audio, other particle effects or previous exports.
inline uint32_t weatherSeed(uint64_t tick) {
    return uint32_t(tick)*0x9e3779b9u ^ uint32_t(tick>>32) ^ 0x57454154u;
}

// A water impact consumes a variable number of samples depending on collisions
// and the remaining ripple budget. Never let that move the next rain shower.
template<bool Impacts=false>
inline WeatherUnit weatherSource(PlaybackState const& state,WeatherUnit live) {
    if(!(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE)) return live;
    static thread_local std::minstd_rand rng;
    auto const tick=weatherTick(state,0);
    rng.seed(weatherSeed(tick) ^ (Impacts?0x494d5043u:0u));
    return [](){return std::generate_canonical<float,24>(rng);};
}
}
