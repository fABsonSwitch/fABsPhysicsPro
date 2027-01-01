#pragma once
#include "PlaybackState.h"

namespace physics_pro::replay {
// Live state for hooks that can run before the client tick. Any thread.
PlaybackState current();

// One sample per particle pass, even when the ocean and precipitation
// both draw. Live draws without replay data never query the plugin.
class ReplayDrawClock {
    PlaybackState value{};
    bool read{};
public:
    PlaybackState const& get() {
        if(!read){value=current();read=true;}
        return value;
    }
};
}
