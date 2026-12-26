#pragma once
namespace physics_pro {
struct SnowConfig {
    int version = 1;
    bool snowPhysics = true;
    bool snowTracks = true;
    double snowTrackDistance = 48.;
    int snowTrackEntities = 6;
    int snowQuality = 0;
};

constexpr bool validSnow(SnowConfig const& c) {
    return c.snowTrackDistance >= 4 && c.snowTrackDistance <= 240 &&
           c.snowTrackEntities >= 1 && c.snowTrackEntities <= 60 &&
           (c.snowQuality == 0 || c.snowQuality == 1);
}
}
