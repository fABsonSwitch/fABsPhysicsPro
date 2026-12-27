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
struct SnowAppearance {
    int version = 1;
    float snowLOD2 = 4.f;
    int snowType = 0;
    bool snowSmoothShading = true;
    bool grassSnowy = true;
    float snowThickness = 0.f;
};

constexpr bool validSnow(SnowConfig const& c) {
    return c.snowTrackDistance >= 4 && c.snowTrackDistance <= 240 &&
           c.snowTrackEntities >= 1 && c.snowTrackEntities <= 60 &&
           (c.snowQuality == 0 || c.snowQuality == 1);
}

constexpr bool validSnowAppearance(SnowAppearance const& c) {
    return c.snowLOD2 > 0.f && c.snowLOD2 <= 64.f &&
           (c.snowType == 0 || c.snowType == 1) &&
           c.snowThickness >= 0.f && c.snowThickness <= 0.5f;
}
}
