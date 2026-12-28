#pragma once
#include "PlaybackState.h"
#include <cstdint>
#include <mutex>
#include <optional>

namespace physics_pro::replay {
struct ViewPoint {double x{},y{},z{};};
inline bool usable(ViewPoint p) {
    return std::abs(p.x)<=30000000 && std::abs(p.z)<=30000000 && std::abs(p.y)<65536;
}
inline double distance(ViewPoint a,ViewPoint b) {return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);}

// Camera of the last on-screen world pass. Written by the renderer, read by
// the tick. Expires when a level stops drawing.
class RenderedView {
    static constexpr unsigned maxAge=20;
    std::mutex mutex;
    std::uintptr_t level{};
    ViewPoint point{};
    unsigned age{};
public:
    void record(std::uintptr_t id,ViewPoint p) {
        std::lock_guard lock(mutex);
        if(!id || !usable(p)) return;
        level=id;point=p;age=0;
    }
    // Call once per client tick.
    std::optional<ViewPoint> tick(std::uintptr_t id) {
        std::lock_guard lock(mutex);
        if(!level || id!=level) return {};
        if(++age>maxAge) {level=0;return {};}
        return point;
    }
    void reset() {std::lock_guard lock(mutex);level=0;}
};

// An export can apply its camera only while drawing, so the tick may see the
// observer instead. Prefer the camera that was drawn. Editor playback and
// live play keep their existing rules.
inline std::optional<ViewPoint> effectView(PlaybackState const& state,ViewPoint client,
                                           std::optional<ViewPoint> const& drawn) {
    if(!(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE)) return {};
    if((state.flags&PLAYBACK_STATE_EXPORTING) && drawn) return drawn;
    if(freeView(state,client.x,client.y,client.z)) return client;
    return {};
}
}
