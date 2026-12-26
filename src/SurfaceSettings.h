#pragma once
namespace physics_pro {
struct SurfaceConfig {
    int version = 1;
    bool nativePrecipitation = true;
    bool oceanRipples = true;
    float oceanRainPuddleAmount = 0.5f;
    bool oceanRainDropParticles = false;
    float particleRainOpacity = 1.f;
    float particleSnowOpacity = 1.f;
    float particleDustOpacity = 1.f;
};
constexpr bool validSurface(SurfaceConfig const& c) {
    auto unit=[](float v){return v>=0.f && v<=1.f;};
    return unit(c.oceanRainPuddleAmount) && unit(c.particleRainOpacity) &&
           unit(c.particleSnowOpacity) && unit(c.particleDustOpacity);
}
}
