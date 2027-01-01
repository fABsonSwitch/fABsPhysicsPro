#include "PlaybackState.h"
#include <cassert>
#include <cstdio>
#include <limits>

namespace {
PlaybackState state{};
bool read(PlaybackState* out) {
    assert(out->structSize==sizeof(state));
    *out=state;
    return true;
}
}
int main() {
    using namespace physics_pro::replay;
    PlaybackApiV1 api{};
    api.structSize=sizeof(api);
    api.apiVersion=PLAYBACK_API_VERSION;
    assert(!snapshot(nullptr).structSize && !snapshot(&api).structSize);
    api.getState=read;
    state.structSize=sizeof(state);
    state.apiVersion=PLAYBACK_API_VERSION;
    assert(snapshot(&api).structSize==sizeof(state));
    api.structSize=8;
    assert(!snapshot(&api).structSize);
    api.structSize=sizeof(api);
    ++api.apiVersion;
    assert(!snapshot(&api).structSize);
    --api.apiVersion;
    --state.structSize;
    assert(!snapshot(&api).structSize);
    ++state.structSize;
    ++state.apiVersion;
    assert(!snapshot(&api).structSize);
    --state.apiVersion;
    Timeline timeline;
    auto expect=[&](unsigned flags,unsigned gen,bool active,bool clear,bool hold) {
        state.flags=flags;
        state.seekGeneration=gen;
        auto s=timeline.advance(snapshot(&api));
        assert(s.localCamera()==!active);
        assert(s.replay==active && s.clear==clear && s.hold==hold);
    };
    constexpr unsigned play=PLAYBACK_STATE_REPLAY_ACTIVE;
    constexpr unsigned pause=play|PLAYBACK_STATE_REPLAY_PAUSED;
    constexpr unsigned fast=play|PLAYBACK_STATE_CATCHING_UP;
    state.cameraMode=PLAYBACK_CAMERA_FREECAM;
    assert(!freeView(state,120,80,-120));
    state.flags=PLAYBACK_STATE_RECORDING;
    assert(!freeView(state,120,80,-120));
    state.flags=play;
    assert(freeView(state,120,80,-120));
    assert(!freeView(state,std::numeric_limits<double>::quiet_NaN(),80,-120));
    assert(!freeView(state,120,-65536,-120));
    assert(!freeView(state,120,80,30000001));
    state.cameraMode=PLAYBACK_CAMERA_FIRST_PERSON;
    assert(!freeView(state,120,80,-120));
    state.cameraMode=PLAYBACK_CAMERA_THIRD_PERSON;
    assert(!freeView(state,120,80,-120));
    expect(0,0,false,false,false);
    expect(PLAYBACK_STATE_RECORDING|PLAYBACK_STATE_RECORDING_PAUSED,1,false,false,false);
    expect(play,1,true,true,false);
    state.cameraMode=PLAYBACK_CAMERA_FREECAM;
    expect(play,1,true,false,false);
    state.currentTick=999;
    expect(play,1,true,false,false);
    expect(pause,1,true,false,true);
    expect(pause|PLAYBACK_STATE_EXPORTING,1,true,false,false);
    expect(fast,2,true,true,true);
    expect(fast,3,true,false,true);
    expect(fast|PLAYBACK_STATE_EXPORTING,3,true,false,true);
    expect(pause,3,true,true,true);
    expect(play,3,true,false,false);
    expect(play,4,true,true,false);
    expect(0,5,false,true,false);
    expect(0,6,false,false,false);
    expect(play,6,true,true,false);
    assert(timeline.advance(snapshot(nullptr)).clear);
    assert(!timeline.advance(snapshot(nullptr)).clear);
    std::puts("Playback ABI, recording, pause, seek, catch-up, export and exit passed");
}
