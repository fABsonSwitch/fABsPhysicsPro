#pragma once
#include "WaterEntry.h"
#include "WaveApi.h"
#include "BoatPose.h"
#include "SurfaceClock.h"
#include "FftContacts.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>

namespace physics_pro {
enum class Cell { Air, StillWater, Other, Flowing };
constexpr int oceanRange = 32;

// OceanProcessor's first obstruction on either side limits this column.
// Unloaded columns and unsupported liquid types are treated as shore.
template<class Probe>
int clearDepth(int x, int y, int z, Probe&& block) {
    if (block(x,y,z) != Cell::StillWater || block(x,y+1,z) != Cell::Air) return 0;
    for (int i=1; i<oceanRange; ++i) {
        auto const below=block(x,y-i,z);
        if ((below!=Cell::StillWater && below!=Cell::Flowing) || (i>1 && block(x,y+i,z)!=Cell::Air)) return i;
    }
    return oceanRange;
}

// OceanLayer's two max-minus-one sweeps are a Manhattan distance transform.
// At one texel they reduce to the minimum of distance plus column clearance.
template<class Depth>
float textureWeight(int x, int z, Depth&& depth) {
    int limit = std::clamp(depth(x,z), 0, oceanRange);
    for (int r=1; r<limit; ++r) {
        for (int i=0; i<r; ++i) {
            int const j = r-i;
            int const closest = std::min({depth(x+i,z+j), depth(x+j,z-i), depth(x-i,z-j), depth(x-j,z+i)});
            limit = std::min(limit, r + closest);
            if (limit <= r) break;
        }
    }
    int const encoded = 255 - std::clamp((oceanRange + 2 - limit) * (256 / oceanRange), 0, 255);
    return float(encoded) / 255.f;
}

template<class Depth, class Weight>
float surfaceWeight(double x, double z, Depth&& depth, Weight&& weight) {
    int const ix = int(std::floor(x)), iz = int(std::floor(z));
    if (depth(ix, iz) == 0) return 0.f;
    float const fx = float(x-ix), fz = float(z-iz);
    auto row = [&](int rz) {
        float const a = weight(ix, rz);
        return fx == 0.f ? a : a + fx * (weight(ix+1, rz) - a);
    };
    float const a = row(iz);
    return fz == 0.f ? a : a + fz * (row(iz+1) - a);
}

template<class Depth>
float surfaceWeight(double x, double z, Depth&& depth) {
    return surfaceWeight(x, z, depth, [&](int a, int b) { return textureWeight(a,b,depth); });
}

class WaterCache {
    struct Column {
        uint64_t stamp{};
        int x{}, y{}, z{}, depth{};
    };
    std::array<Column, 128 * 128> columns{};
    uint64_t tick{};
    int budget{};
public:
    // Bedrock work budget shared by all boats. Each column needs at most 63 block reads.
    static constexpr int maxColumns = 64;
    static constexpr int refreshTicks = 100;
    void beginTick() { ++tick; budget = maxColumns; }
    template<class Reader>
    int depth(int x, int y, int z, Reader&& read) {
        auto& c = columns[(unsigned(x) & 127u) + (unsigned(z) & 127u) * 128u];
        bool const hit = c.stamp && c.x == x && c.y == y && c.z == z;
        if (hit && tick - c.stamp < refreshTicks) return c.depth;
        // A deferred refresh is not a new shoreline. Keep only this exact
        // column while waiting for the next tick's sampling budget.
        if (!budget) return hit ? c.depth : 0;
        --budget;
        c = {tick, x, y, z, read(x,y,z)};
        return c.depth;
    }
};

struct BoatHeave {
    double offset{}, velocity{};
    bool airborne{};
    Impact step(double surface) {
        bool const previous = airborne;
        double const difference = surface - offset;
        double const factor = std::min(1., std::abs(difference)/0.5);
        velocity = difference >= 0. ? (velocity + 0.24100000000000002 * factor) * 0.6
                                    : (velocity - 0.040999999999999995 * factor) * 0.95;
        airborne = offset - surface > 0.075;
        offset += velocity;
        if (previous == airborne || velocity >= -0.11) return {};
        double const t = std::clamp((velocity - (-0.11)) / (-0.25 - (-0.11)), 0., 1.);
        return {int(75. + t * 75.), 0.5 + t * 0.5};
    }
};

class BoatWater {
    struct Hull {
        BoatHeave heave;
        Tilt roll, pitch;
        PoseFrame pose;
        bool seen{};
    };
    std::unordered_map<uint64_t, Hull> hulls;
    std::unique_ptr<WaterCache> cache;
    std::uintptr_t dimension{};
    FppWaveStateV1 state{};
    SurfaceClock clock;
    OceanTicks oceanTicks;
    std::unique_ptr<fft::Contacts> contacts;
    fft::Frame spectral{};
    WaveControls profileWaves{};
    bool routed{};
    FppWaveApiV1 const* api{};
    int anchorX{}, anchorZ{};
    bool anchored{};
    std::vector<PoseFrame> frames;
public:
    fft::Frame const& spectrum() const { return spectral; }
    double simulationTime() const { return contacts ? contacts->simulationTime() : 0.; }
    double phasePerTick() const { return contacts ? contacts->phasePerTick() : 0.; }
    FppWaveStateV1 const& waveState() const { return state; }

    void anchorAt(double x, double z) {
        if (!(std::abs(x)<INT32_MAX/2 && std::abs(z)<INT32_MAX/2)) return;
        int const chunkX = int(std::floor(x/16.)) * 16;
        int const chunkZ = int(std::floor(z/16.)) * 16;
        if (!anchored || std::abs(double(chunkX)-anchorX) > 36000 || std::abs(double(chunkZ)-anchorZ) > 36000) {
            anchorX = chunkX;
            anchorZ = chunkZ;
            anchored = true;
            hulls.clear();
        }
    }

    void begin(std::uintptr_t dimensionId, FppWaveApiV1 const* waves, float rain, float thunder,
               ExportedOcean pack={},int gameTime=0,std::optional<uint64_t> levelTick={},
               fft::Clock const* replayClock=nullptr) {
        if (!waves) { *this = {}; return; }
        if (dimension != dimensionId || !api) {
            *this = {};
            dimension = dimensionId;
            api = waves;
            api->initialize(&state);
            // Captured once. Later changes wait for the next start.
            routed=pack.controls && pack.tickClock && pack.fftSide;
            if(routed) {
                profileWaves=pack.waves;
                state.height_multiplier=profileWaves.height;
                state.base_speed=profileWaves.speed;
                state.horizontal_scale=profileWaves.scale;
            }
        }
        if(pack.tickClock) {
            if(routed && pack.phaseSignal && levelTick) gameTime=oceanTicks.sample(gameTime,*levelTick);
            anchorX=pack.originX; anchorZ=pack.originZ;
            anchored=true;
            clock.update(state,*api,gameTime,rain,thunder,routed ? &profileWaves : nullptr);
            if(pack.fftSide) {
                if(!contacts) {
                    fft::Settings profile;
                    profile.resolution=int(pack.fftSide);
                    profile.heading(pack.heading);
                    if(routed) {
                        profile.displacement=profileWaves.height;
                        profile.area=profileWaves.scale;
                    }
                    contacts=std::make_unique<fft::Contacts>(profile,profileWaves);
                }
                spectral=contacts->advance(gameTime,rain,thunder,replayClock);
            }
        } else api->advance(&state, 1./20., rain, thunder);
        if (cache) cache->beginTick();
    }

    template<class Reader>
    Impact update(uint64_t id, WakeInput& boat, int layer, Reader&& read,
                  double* lift=nullptr, bool sticky=false) {
        if (!api || !id) return {};
        auto const& p = boat.position;
        auto const& f = boat.forward;
        if (!(std::abs(p.x) < INT32_MAX/2 && std::abs(p.z) < INT32_MAX/2 &&
              std::isfinite(p.y) && std::abs(f.x) <= 1. && std::abs(f.z) <= 1. && std::isfinite(f.y))) return {};
        if (!cache) {
            cache = std::make_unique<WaterCache>();
            cache->beginTick();
        }
        if (!anchored) anchorAt(p.x, p.z);
        auto depth = [&](int x, int z) { return cache->depth(x, layer, z, read); };
        // Do not turn a budget miss or an unknown column into a sudden wave impact.
        if (depth(int(std::floor(p.x)), int(std::floor(p.z))) == 0) return {};
        struct Texel { int x, z; float weight; };
        // Five probes share up to twenty corner values, usually considerably fewer.
        std::array<Texel,20> samples;
        size_t used = 0;
        auto texel = [&](int x, int z) {
            for (size_t i=0; i<used; ++i)
                if (samples[i].x == x && samples[i].z == z) return samples[i].weight;
            float const weight = textureWeight(x,z,depth);
            if (used < samples.size()) samples[used++] = {x,z,weight};
            return weight;
        };
        auto height = [&](double x, double y, double z) {
            float const weight = surfaceWeight(x,z,depth,texel);
            FppWavePointV1 point{x,y,z,anchorX,anchorZ,layer,weight};
            FppWaveSampleV1 value{};
            float const amplitude=13.f*state.height_multiplier*state.height_factor;
            return weight && fft::contact(spectral,point,amplitude,*api,state,value) ? value.offset : 0.;
        };
        double const center = height(p.x,p.y,p.z);
        auto& hull = hulls[id];
        hull.seen = true;
        hull.pose.id = id;
        hull.pose.previous = hull.pose.current;
        Impact impact{};
        if (sticky) hull.heave = BoatHeave{center,0.,false};
        else impact = hull.heave.step(center);
        if (lift) *lift = hull.heave.offset;
        impact.surfaceOffset=center;
        boat.inPhysicsAir = hull.heave.airborne;
        double const bow = height(p.x+f.x,p.y,p.z+f.z);
        double const stern = height(p.x-f.x,p.y,p.z-f.z);
        double const right = height(p.x+f.z,p.y,p.z-f.x);
        double const left = height(p.x-f.z,p.y,p.z+f.x);
        hull.roll.step(std::atan2(left-right, 2.), boat.inPhysicsAir);
        hull.pitch.step(std::atan2(stern-bow, 2.), boat.inPhysicsAir);
        hull.pose.current = {hull.heave.offset, hull.roll.angle, hull.pitch.angle,
                             hull.heave.velocity, uint32_t(boat.inPhysicsAir), 0};
        // The emission origin is the unshifted world position, so add the raw bow height.
        if (!boat.inPhysicsAir && depth(int(std::floor(p.x+f.x)), int(std::floor(p.z+f.z))) > 0)
            boat.surfaceOffset = (f.y == 0. ? bow : height(p.x+f.x, p.y+f.y, p.z+f.z));
        return impact;
    }

    void finish() {
        frames.clear();
        for (auto i=hulls.begin(); i!=hulls.end();) {
            if (!i->second.seen) i = hulls.erase(i);
            else {
                frames.push_back(i->second.pose);
                i->second.seen = false;
                ++i;
            }
        }
        publishPoses(frames);
    }
};
}
