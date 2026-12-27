#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace physics_pro::debris {
// Advance at the wall-clock rate between snapshots. Ease back to Bedrock's
// phase when it stalls or jumps, without stepping outside the available pair.
struct DebrisClock {
    uint64_t last{};
    double fraction{};
    double sample(uint64_t serial,double engine,double ms,bool history=false) {
        engine=std::isfinite(engine)?std::clamp(engine,0.,1.):0.;
        // Half a tick of history absorbs a late client tick without
        // extrapolating through a new contact or a collision plane.
        double const back=history?.5:0.;
        auto const target=engine-back;
        if(last && (serial==last || serial==last+1) && ms>=0 && ms<100) {
            double const from=fraction-double(serial-last);
            double const advance=ms*.02;
            // Drift correction bounded to 20 percent of this frame's travel.
            double const prediction=from+advance;
            double const limit=advance*.2;
            auto const step=advance+std::clamp((target-prediction)*.16,-limit,limit);
            // Preserve a little motion for the next frame when a tick
            // arrives late. Never step through an unobserved collision.
            auto const available=1.-from;
            double const travel=history && available<step*1.5 ?
                available*step/(step+available/3.) : step;
            fraction=std::clamp(from+travel,history?-1.:0.,1.);
        } else fraction=target;
        last=serial;
        return fraction;
    }
};
}
