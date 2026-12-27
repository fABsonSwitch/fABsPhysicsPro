#pragma once
#include <cmath>
#include <cstdint>
class Level;
namespace physics_pro {
class WeatherScene;
namespace liquid {
struct Settings {
    int version=2;
    bool liquidPhysics=true;
    int liquidComputeAmount=4;
    float liquidComputeParticleSize=.075f,liquidComputeViscosity=.08f,liquidComputeFriction=.3f;
    float liquidComputeShrinkTime=1.f,particleLifetimeLiquids=6.f,particleLifetimeVarianceLiquids=3.f;
    float liquidComputeSoundVolume=1.f;
    uint32_t cpuParticleBudget=3072;
    // Optional edge capture for mouse clicks shorter than one game tick.
    int quickUseMouseButton=2;
    bool valid() const {
        return quickUseMouseButton>=0 && quickUseMouseButton<=6 && cpuParticleBudget>0 && cpuParticleBudget<=4096 && liquidComputeAmount>=0 &&
            liquidComputeAmount<=128 && liquidComputeParticleSize>=.025f && liquidComputeParticleSize<=.25f &&
            liquidComputeViscosity>=0 && liquidComputeViscosity<=1 &&
            liquidComputeFriction>=0 && liquidComputeFriction<=1 &&
            liquidComputeShrinkTime>=.05f && std::isfinite(liquidComputeShrinkTime) &&
            particleLifetimeLiquids>=0 && particleLifetimeVarianceLiquids>=0 &&
            std::isfinite(particleLifetimeLiquids+particleLifetimeVarianceLiquids) &&
            liquidComputeSoundVolume>=0 && std::isfinite(liquidComputeSoundVolume);
    }
};
void setVolume(float value);
bool start(Settings const&);
void update(Level&,WeatherScene&,bool,bool);
void reset();
bool stop();
}
}
