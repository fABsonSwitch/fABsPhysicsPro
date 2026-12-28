#pragma once
#include "PlaybackState.h"

namespace physics_pro::replay {
// Live state for hooks that can run before the client tick. Any thread.
PlaybackState current();
}
