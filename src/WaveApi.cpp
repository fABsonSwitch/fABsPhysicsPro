#define FPP_BUILDING_WAVES
#include "WaveApi.h"
#include "BoatApi.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {
bool positiveOrZero(double value) { return std::isfinite(value) && value >= 0.; }

bool valid(FppWaveStateV1 const& s) {
    return s.reserved == 0 && positiveOrZero(s.ocean_time) &&
           s.ocean_time <= std::numeric_limits<float>::max() &&
           positiveOrZero(s.base_speed) && positiveOrZero(s.height_multiplier) &&
           positiveOrZero(s.horizontal_scale) && positiveOrZero(s.height_factor) &&
           positiveOrZero(s.speed_factor) && std::isfinite(13.f * s.height_multiplier * s.height_factor);
}

uint32_t initialize(FppWaveStateV1* state) {
    if (!state) return 0;
    *state = {0., 1.f, 1.f, 1.f, 1.f, 1.f, 0};
    return 1;
}

// OceanWorld.update. Only the smoothing interval is limited to a quarter second.
uint32_t advance(FppWaveStateV1* state, double seconds, float rain, float thunder) {
    if (!state || !valid(*state) || !positiveOrZero(seconds) || !positiveOrZero(rain) ||
        !positiveOrZero(thunder) || rain > 1.f || thunder > 1.f) return 0;
    auto next = *state;
    float const weather = rain * 0.75f + thunder * 0.25f;
    float const blend = float(1. - std::exp(-4. * std::min(seconds, 0.25)));
    next.speed_factor += (0.9f + 0.2f * weather - next.speed_factor) * blend;
    next.height_factor += (0.7f + 0.4f * weather - next.height_factor) * blend;
    next.ocean_time += seconds * next.speed_factor * next.base_speed;
    if (!valid(next)) return 0;
    *state = next;
    return 1;
}

struct Band {
    double x, z, frequency, speed, weight, detail;
};

auto const& bands() {
    static auto const table = [] {
        std::array<Band, 15> values{};
        double angle = 0., frequency = 6., speed = 2., weight = 1.;
        for (auto& band : values) {
            band = {std::sin(angle), std::cos(angle), frequency, speed, weight, std::pow(weight, 0.75)};
            angle += 12.;
            frequency *= 1.18;
            speed *= 1.07;
            weight *= 0.8;
        }
        return values;
    }();
    return table;
}

uint32_t sample(FppWaveStateV1 const* state, FppWavePointV1 const* p, FppWaveSampleV1* result) {
    if (!state || !p || !result || !valid(*state) || !std::isfinite(p->x) || !std::isfinite(p->y) ||
        !std::isfinite(p->z) || !positiveOrZero(p->weight)) return 0;
    double const amplitude = 13.f * state->height_multiplier * state->height_factor;
    double const layerDistance = std::abs(p->y - p->layer_y);
    FppWaveSampleV1 out{};
    out.normal_y = 1.;
    if (layerDistance > amplitude * 0.5 || p->anchor_x == INT32_MAX) {
        *result = out;
        return 1;
    }

    // WaveFunction: shared phases for the first 13 bands, plus two for the normal.
    double const scale = 0.035 * state->horizontal_scale;
    double x = (p->x - p->anchor_x) * scale;
    double z = (p->z - p->anchor_z) * scale;
    double const time = static_cast<float>(state->ocean_time) * 0.45;
    double const drag = std::clamp(p->weight * 2., 0.1, 1.);
    double sum = 0., nx = 0., nz = 0., weights = 0.;
    int index = 0;
    for (auto const& band : bands()) {
        double const phase = (band.x*x + band.z*z) * band.frequency + time * band.speed;
        if (!std::isfinite(phase)) return 0;
        double const wave = std::exp(std::sin(phase) - 1.);
        double const slope = wave * std::cos(phase) * band.weight;
        nx += slope * band.x * band.detail;
        nz += slope * band.z * band.detail;
        x -= slope * band.x * 0.048 * drag;
        z -= slope * band.z * 0.048 * drag;
        weights += band.weight;
        if (++index <= 13) {
            sum += wave * band.weight;
            if (index == 13) out.height = (sum / weights * amplitude) * p->weight - amplitude * p->weight * 0.5;
        }
    }

    // The Java direction divisor uses the original squared length, not its square root.
    double const magnitude2 = nx*nx + nz*nz;
    if (magnitude2 > 0.) {
        double const strength = -(amplitude / 13.) * std::max(0.1, double(p->weight));
        nx = nx / std::pow(weights, 0.25) / magnitude2 * strength;
        nz = nz / std::pow(weights, 0.25) / magnitude2 * strength;
        double const length = std::hypot(nx, 0.6, nz);
        out.normal_x = nx / length;
        out.normal_y = 0.6 / length;
        out.normal_z = nz / length;
    }

    // ProxyOceanLayer.warpFunction and calculateWaveNormal.
    double const falloff = std::max(1., amplitude * 0.5 - 1.);
    double const warp = 1. - std::clamp(layerDistance - 1., 0., falloff) / falloff;
    out.offset = out.height * warp;
    double const still = p->layer_y + 8. / 9.;
    double const displaced = still + out.height;
    if (p->y > still && p->y > displaced) {
        out.contact = FPP_WAVE_AIR;
    } else {
        out.contact = FPP_WAVE_INSIDE;
        out.force_x = out.normal_x * warp;
        out.force_z = out.normal_z * warp;
        out.force_y = p->y >= still ? 1. : (p->y > displaced ? -1. : 0.);
    }
    *result = out;
    return 1;
}
constexpr FppWaveApiV1 api{sizeof(FppWaveApiV1), FPP_WAVE_ABI_V1, initialize, advance, sample};
}

extern "C" FppWaveApiV1 const* fABsPhysicsPro_GetWaveApi(uint32_t version) {
    return version == FPP_WAVE_ABI_V1 && fABsPhysicsPro_GetBoatApi(FPP_BOAT_ABI_V1) ? &api : nullptr;
}
