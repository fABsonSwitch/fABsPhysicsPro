#pragma once
#include "WindApi.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace physics_pro {
inline constexpr char windEvent[]="fabsphysicspro.weather.wind";
inline constexpr double windSeconds=62.95; // 2,776,095 mono samples at 44100 Hz
void stopWindAudio();

struct WindCue {
    float volume,pitch,offsetSeconds;
};

// The input snapshot already contains Java's 5% gain and 7.5% pitch smoothing.
// The user volume multiplier belongs *after* that envelope.
inline WindCue windCue(FppCameraWindV1 const& sample,float multiplier,double phase=0.) {
    float const gain=std::isfinite(multiplier) && std::isfinite(sample.volume)
        ? std::clamp(std::clamp(sample.volume,0.f,1.f)*std::max(0.f,multiplier),0.f,1.f)
        : 0.f;
    float const pitch=std::isfinite(sample.pitch) ? std::clamp(sample.pitch,0.5f,2.f) : 1.f;
    double const offset=std::isfinite(phase) && phase>0 ? std::fmod(phase,windSeconds) : 0.;
    return {gain,pitch,std::min(float(offset),std::nextafter(float(windSeconds),0.f))};
}

// One owner on the client thread. A backend supplies play(WindCue) -> optional<uint64_t>,
// playing(uint64_t) and stop(uint64_t). No server handles or global category controls.
// Bounded replacements are a fallback while the SDK exposes no typed loop controls.
class WindAudio {
    std::optional<uint64_t> handle;
    uintptr_t world=0;
    uint64_t last=0,started=0;
    double phase=0.;
    WindCue active{0,1,0};
    bool retry=false, confirmed=false;
    static constexpr uint64_t retuneTicks=4, retryTicks=100;
public:
    template<class Backend>
    void reset(Backend& backend) {
        if(handle) backend.stop(*handle);
        *this={};
    }

    template<class Backend>
    void update(uintptr_t id,FppCameraWindV1 const& sample,float multiplier,Backend& backend) {
        if(!id || id!=world || sample.tick<last) reset(backend);
        if(!id) return;
        if(world) {
            phase=std::fmod(phase+double(sample.tick-last)*0.05*active.pitch,windSeconds);
        }
        world=id;
        last=sample.tick;
        auto const request=windCue(sample,multiplier,phase);
        if(request.volume<0.001f) {
            if(handle) backend.stop(*handle);
            handle.reset();
            active=request;
            return;
        }
        if(retry && last-started<retryTicks) return;
        if(handle) {
            auto const age=last-started;
            if(age<retuneTicks) return;
            if(!backend.playing(*handle)) {
                handle.reset();
                // A missing pack can return a handle which never becomes audible.
                if(!confirmed && active.offsetSeconds+0.05*double(age)*active.pitch<windSeconds) {
                    retry=true;
                    return;
                }
            } else {
                confirmed=true;
                if(std::abs(active.volume-request.volume)<0.02f &&
                   std::abs(active.pitch-request.pitch)<0.025f) return;
                backend.stop(*handle);
                handle.reset();
            }
        }
        started=last;
        active=request;
        handle=backend.play(request);
        retry=!handle;
        confirmed=false;
    }
};
}
