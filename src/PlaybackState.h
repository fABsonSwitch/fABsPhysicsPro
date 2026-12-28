#pragma once
#include "third_party/playback/abi.h"
#include <cstddef>

namespace physics_pro::replay {
// Playback SDK v1.0.0-alpha.1 (wo55555/playback-sdk, cfe8c8ff).
inline PlaybackState snapshot(PlaybackApiV1 const* api) {
    PlaybackState state{};
    state.structSize=sizeof(state);
    if(!api || api->structSize<offsetof(PlaybackApiV1,getState)+sizeof(api->getState) ||
       api->apiVersion!=PLAYBACK_API_VERSION || !api->getState || !api->getState(&state) ||
       state.structSize<offsetof(PlaybackState,seekGeneration)+sizeof(state.seekGeneration) ||
       state.apiVersion!=PLAYBACK_API_VERSION) return {};
    return state;
}

struct Step {
    bool replay, clear, hold;
};

class Timeline {
    bool active{},catchingUp{};
    std::uint64_t generation{};
public:
    Step advance(PlaybackState const& state) {
        bool const now=(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE)!=0;
        bool const fast=now && (state.flags&PLAYBACK_STATE_CATCHING_UP);
        bool const paused=now && (state.flags&PLAYBACK_STATE_REPLAY_PAUSED) &&
                          !(state.flags&PLAYBACK_STATE_EXPORTING);
        // Clear once on entering catch-up, and flush queued world edits at
        // its end. Never infer a rewind from daylight or camera movement.
        bool const clear=now!=active || fast!=catchingUp ||
                         (now && !fast && generation!=state.seekGeneration);
        active=now;
        catchingUp=fast;
        generation=state.seekGeneration;
        return {now,clear,fast || paused};
    }
};
}
