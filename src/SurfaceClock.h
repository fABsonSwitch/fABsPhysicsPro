#pragma once
#include "OceanClassic.h"
#include "OceanPackets.h"
#include <algorithm>
#include <cstdint>

namespace physics_pro {
// Startup values shared with the water shader. Callers supply values already
// snapped to the marker precision. The defaults match earlier exports.
using WaveControls=ocean_packets::Controls;
struct ExportedOcean {
    bool tickClock{};
    int32_t originX{},originZ{};
    float heading{};
    uint32_t fftSide{};
    bool ripples{},relay{},liquid{},windHeading{},triangles{},phaseSignal{},pauseSignal{};
    // Off for every existing pack. Set only when the pack receives the markers.
    bool controls{};
    WaveControls waves{};
};

// The Arke worldTime uniform is the time of day. Counting relative changes
// instead of using it directly keeps a /time command from moving the sea.
class SurfaceClock {
    int previous=-1;
    unsigned age{};
public:
    static constexpr int period=24000;
    static constexpr int elapsed(int now,int before) {
        int const dt=(now-before+period)%period;
        return dt<=20 ? dt : 1;
    }
    void update(FppWaveStateV1& state,FppWaveApiV1 const& api,int gameTime,float rain,float thunder,
                WaveControls const* waves=nullptr) {
        int const now=(gameTime%period+period)%period;
        rain=std::clamp(rain,0.f,1.f);
        thunder=std::clamp(thunder,0.f,1.f);
        // The first client ticks can precede the initial world time packet.
        if(previous<0 || (age<4 && previous<4 && now>20)) {
            float const storm=waves ? waves->weather(rain,thunder) : 0.75f*rain+0.25f*thunder;
            state.speed_factor=0.9f+0.2f*storm;
            state.height_factor=0.7f+0.4f*storm;
            state.ocean_time=double(now)*0.045;
        } else {
            classic::Settings settings;
            if(waves) {
                settings.oceanWaveHeightMultiplier=waves->height;
                settings.oceanBaseSpeed=waves->speed;
                settings.oceanHorizontalWaveScale=waves->scale;
                settings.oceanWeatherClear=waves->clear;
                settings.oceanWeatherRain=waves->rain;
                settings.oceanWeatherThunder=waves->thunder;
            }
            for(int n=elapsed(now,previous);n>0;--n) {
                if(waves) classic::advance(state,0.05,rain,thunder,settings);
                else api.advance(&state,0.05,rain,thunder);
            }
        }
        previous=now;
        if(age<4) ++age;
    }
};
}
