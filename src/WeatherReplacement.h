#pragma once
#include <cstdint>

namespace physics_pro {
// This token describes the single local view which accepted RP precipitation.
// World identity is compared only, never dereferenced from the renderer.
struct WeatherReplacement {
    uintptr_t dimension=0;
    uint64_t updatedMs=0;
    int client=0;
    bool complete=false;
    uintptr_t view=0;

    bool permits(uintptr_t current,int subclient,uint64_t nowMs) const {
        return complete && dimension && current==dimension && client==subclient &&
               nowMs>=updatedMs && nowMs-updatedMs<=1000;
    }

    template<class Positions>
    uint64_t removeSplashes(Positions& positions,uintptr_t current,uintptr_t camera,uint64_t nowMs) const {
        if(!view || view!=camera || !permits(current,client,nowMs)) return 0;
        auto const count=positions.size();
        positions.clear();
        return count;
    }

    template<class Weather>
    bool apply(Weather& weather,uintptr_t current,int subclient,uint64_t nowMs) const {
        if(!permits(current,subclient,nowMs)) return false;
        auto& params=*weather.mParams;
        using Kind=typename Weather::PrecipitationType;
        weather.mDensityRain=0.f;
        weather.mDensitySnow=0.f;
        params[static_cast<unsigned>(Kind::Rain)].fAlpha=0.f;
        params[static_cast<unsigned>(Kind::Snow)].fAlpha=0.f;
        return true;
    }
};
}
