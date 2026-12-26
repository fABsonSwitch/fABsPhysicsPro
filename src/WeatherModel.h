#pragma once
#include "Wind.h"
#include <optional>

namespace physics_pro {
enum class Precipitation { None, Rain, Snow, Dust };
struct WeatherConfig {
    int version = 1;
    bool weatherParticles = true;
    bool windPhysics = true;
    float weatherClearStrength = 0.1f;
    float weatherRainStrength = 1.f;
    float weatherThunderStrength = 1.4f;
    int weatherRainParticleAmount = 5;
    int weatherThunderParticleAmount = 2;
    int extraParticlesPerTick = 12;
};

inline bool validWeather(WeatherConfig const& c) {
    // Guard native work and float-to-integer conversion on malformed local config.
    auto amount = [](int n){return n >= 0 && n <= 1000;};
    auto strength = [](float s){return std::isfinite(s) && s >= 0 && s <= 100.f;};
    return amount(c.weatherRainParticleAmount) && amount(c.weatherThunderParticleAmount)
        && c.extraParticlesPerTick >= 0 && c.extraParticlesPerTick <= 128
        && strength(c.weatherClearStrength) && strength(c.weatherRainStrength)
        && strength(c.weatherThunderStrength);
}

inline float windStrength(WeatherConfig const& c, float rain, float thunder) {
    return c.windPhysics ? (rain*c.weatherRainStrength + thunder*c.weatherThunderStrength)*0.3333f
                             + c.weatherClearStrength : 0.f;
}

inline int precipitationDensity(WeatherConfig const& c, float rain, float thunder) {
    if (!c.weatherParticles || !(rain > 0 && rain <= 1 && thunder >= 0 && thunder <= 1) || !validWeather(c))
        return 0;
    return int(rain*float(c.weatherRainParticleAmount)) + int(thunder*float(c.weatherThunderParticleAmount));
}

// Public weather methods on the loaded Bedrock dimension supply both climate gates.
inline Precipitation climate(bool desert, bool precipitating, bool raining) {
    if (desert) return Precipitation::Dust;
    if (!precipitating) return Precipitation::None;
    return raining ? Precipitation::Rain : Precipitation::Snow;
}

template<class Height>
int exposedVolume(int x, int y, int z, Height&& height) {
    int volume = 0;
    for (int i=-6; i<=6; ++i)
        for (int j=-6; j<=6; ++j)
            if (i*i+j*j <= 36) volume += std::clamp(y+6-height(x+i,z+j),0,12);
    return volume;
}

template<class Random>
Vector launchWeather(Precipitation kind, Vector wind, float strength, Random&& unit) {
    if (kind == Precipitation::None) return {};
    bool const dust = kind == Precipitation::Dust;
    bool const rain = kind == Precipitation::Rain;
    double const spread = dust ? 0.3 : (rain ? 0.13 : 0.2);
    double const multiplier = dust ? 2. : 1.;
    return {(unit()-0.5)*spread + float(wind.x)*strength*multiplier,
            rain ? -0.6 : -0.05,
            (unit()-0.5)*spread + float(wind.z)*strength*multiplier};
}

struct WeatherBudget {
    int remainder = 0;
    int take(int volume, int density, int cap) {
        // Preserve the reference's 5:7 rain/storm difference even when the original live population
        // would saturate the native cap. Use exact fractions for 200 ticks and seven density steps.
        if (volume <= 0 || density <= 0 || cap <= 0) { remainder = 0; return 0; }
        int const target=std::min(volume,1356)*std::min(density,2000);
        int const rate=std::min(target*7,std::min(128,cap)*200*std::min(7,density));
        int const available=rate+remainder;
        remainder=available%1400;
        return available/1400;
    }
    static int liveTarget(int volume,int density,int limit) {
        if(volume<=0 || density<=0 || limit<=0) return 0;
        auto const target=int64_t(volume)*density;
        auto const ceiling=int64_t(limit)*std::min(7,density)/7;
        return int(std::min(target,ceiling));
    }
};

// A tick-local height cache lets camera shelter and precipitation share loaded-column checks.
// Missing columns are cached too. Nothing survives into a later tick or another dimension.
class WeatherColumns {
    struct Column { bool sampled=false; std::optional<int> height; };
    std::array<Column,169> columns{};
    int x,z;
public:
    WeatherColumns(int x0,int z0):x(x0),z(z0){}
    template<class Read>
    std::optional<int> get(int cx,int cz,Read&& read) {
        int64_t const dx=int64_t(cx)-x, dz=int64_t(cz)-z;
        if(dx < -6 || dx>6 || dz < -6 || dz>6 || dx*dx+dz*dz>36) return {};
        auto& c=columns[size_t((dz+6)*13+dx+6)];
        if(!c.sampled) {
            c.height=read(cx,cz);
            c.sampled=true;
        }
        return c.height;
    }
};
}
