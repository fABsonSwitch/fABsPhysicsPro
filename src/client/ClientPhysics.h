#pragma once
#include <atomic>

namespace physics_pro::controls {
// A session-only gate. The client level tick owns transitions. Hooks that
// receive events between ticks must not queue work while effects are off.
inline std::atomic_bool suspended{};
inline bool paused() noexcept {
    return suspended.load(std::memory_order_acquire);
}
}
