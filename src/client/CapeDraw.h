#pragma once
#include <cstdint>
#include <string_view>

// Ownership of an ordinary skin cape between the native model and the cloth.
namespace physics_pro::wearables::masking {
// The player model is built before the cloth is drawn. Decide from unanswered
// builds instead of ticks: several ticks can pass between two frames, and a
// new cape has no earlier draw at all. Without a draw the native cape returns.
class CapeLease {
    // An animation update can advance the serial within one build. This covers
    // two whole frames.
    static constexpr unsigned limit=4;
    static constexpr std::uint64_t patience=2;
    std::int64_t serial{};
    std::uint64_t since{};
    unsigned waiting{};
public:
    // True while the native cape must stay hidden. Repeat calls are free.
    bool hides(std::int64_t frame,std::uint64_t tick) {
        if(waiting>limit)return false;
        if(!waiting || frame!=serial) {
            serial=frame;since=tick;++waiting;
        } else if(tick>since+patience) waiting=limit+1; // the serial has stopped
        return waiting<=limit;
    }
    // If this build already let the native cape through, defer the first
    // recovered cloth draw until the next build can hide the native one.
    bool beginDraw() {
        if(waiting<=limit)return true;
        answered();
        return false;
    }
    // The cloth was submitted, or the whole player is hidden on purpose.
    void answered() {waiting=0;}
    void failed() {waiting=limit+1;}
};
// The stock player definition binds this empty picture to its cape. It loads
// like any other texture, so drawing it would only hide the real cape.
inline bool placeholderCape(std::string_view path) {
    return path.ends_with("textures/entity/cape_invisible") ||
           path.ends_with("textures/entity/cape_invisible.png");
}
}
