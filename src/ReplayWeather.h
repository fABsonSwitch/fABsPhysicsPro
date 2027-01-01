#pragma once
#include "PlaybackState.h"
#include <optional>
#include <random>

namespace physics_pro::replay {
using WeatherUnit=float(*)();

// A published row covers a single simulation interval, from previous to
// current. During playback the editor clock can diverge from Bedrock's frame
// alpha. Never borrow rows from another seek or extrapolate past a collision.
struct WeatherSample {
    uint64_t generation{};
    int64_t tick{};

    std::optional<float> fraction(PlaybackState const& state,float partial) const {
        if(!(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE) || (state.flags&PLAYBACK_STATE_CATCHING_UP) ||
           generation!=state.seekGeneration || tick<0 || state.currentTick<0)return {};
        auto const delta=state.currentTick-tick;
        if(delta < -1 || delta > 1)return {};
        if(delta)return delta>0?1.f:0.f;
        float const value=(state.flags&PLAYBACK_STATE_HAS_TICK_ALPHA)?state.tickAlpha:
                          (editorPaused(state.flags)?0.f:partial);
        if(!(value>=0.f && value<=1.f))return {};
        return value;
    }
};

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
