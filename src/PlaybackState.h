#pragma once
#include "third_party/playback/abi.h"
#include <cmath>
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

// The editor camera can be far from the local actor. Only trust detached
// coordinates during a reported free-camera replay and inside world bounds.
inline bool freeView(PlaybackState const& state,double x,double y,double z) {
    return (state.flags&PLAYBACK_STATE_REPLAY_ACTIVE) && state.cameraMode==PLAYBACK_CAMERA_FREECAM &&
           std::abs(x)<=30000000 && std::abs(z)<=30000000 && std::abs(y)<65536;
}

inline bool editorPaused(uint32_t flags) {
    return (flags&PLAYBACK_STATE_REPLAY_ACTIVE) && (flags&PLAYBACK_STATE_REPLAY_PAUSED) &&
           !(flags&PLAYBACK_STATE_EXPORTING);
}

struct Step {
    bool replay, clear, hold;
    bool seek; // the same replay continues after this clear
    // Playback supplies a camera, not a local player's interaction ray.
    // Recording still uses the normal game camera.
    bool localCamera() const { return !replay; }
};

class Timeline {
    bool active{},catchingUp{};
    std::uint64_t generation{};
public:
    Step advance(PlaybackState const& state) {
        bool const now=(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE)!=0;
        bool const fast=now && (state.flags&PLAYBACK_STATE_CATCHING_UP);
        bool const paused=editorPaused(state.flags);
        // Clear once on entering catch-up, and flush queued world edits at
        // its end. Never infer a rewind from daylight or camera movement.
        bool const clear=now!=active || fast!=catchingUp ||
                         (now && !fast && generation!=state.seekGeneration);
        bool const seek=clear && now && active;
        active=now;
        catchingUp=fast;
        generation=state.seekGeneration;
        return {now,clear,fast || paused,seek};
    }
};
}
