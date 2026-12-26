#include "WaveApi.h"
#include "BoatRegistry.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

using namespace physics_pro;
bool near(double x, double y) { return std::abs(x - y) < 1e-9; }

int main() {
    static_assert(sizeof(FppWaveApiV1) == 32 && sizeof(FppWavePointV1) == 40);
    static_assert(sizeof(FppWaveStateV1) == 32 && sizeof(FppWaveSampleV1) == 72);
    assert(!fABsPhysicsPro_GetWaveApi(1));
    enableBoats();
    assert(!fABsPhysicsPro_GetWaveApi(0) && !fABsPhysicsPro_GetWaveApi(2));
    auto api = fABsPhysicsPro_GetWaveApi(1);
    assert(api && api->size == sizeof(*api) && api->version == 1);
    FppWaveStateV1 state{};
    assert(!api->initialize(nullptr) && api->initialize(&state));
    assert(state.ocean_time == 0 && state.height_factor == 1 && state.speed_factor == 1);
    FppWavePointV1 p{0, 62, 0, 0, 0, 62, 1};
    FppWaveSampleV1 sample{};
    auto check = [&](double height, double nx, double ny, double nz) {
        assert(api->sample(&state, &p, &sample));
        assert(near(sample.height, height) && near(sample.offset, height));
        assert(near(sample.normal_x, nx) && near(sample.normal_y, ny) && near(sample.normal_z, nz));
        assert(near(std::hypot(nx, ny, nz), 1.));
    };

    // Reference vectors calculated separately with 13- and 15-band double sums.
    check(-1.4046206512710313, 0.5640589056091423, 0.4445022176975204, -0.6958845661925567);
    assert(sample.contact == FPP_WAVE_INSIDE && sample.force_y == -1.);
    assert(near(sample.force_x, sample.normal_x));
    p.y = 61.;
    assert(api->sample(&state, &p, &sample) && sample.force_y == 0.);
    p.y = 63.;
    assert(api->sample(&state, &p, &sample) && sample.contact == FPP_WAVE_AIR && sample.force_y == 0.);
    p.y = 65.75;
    assert(api->sample(&state, &p, &sample) && near(sample.offset, sample.height * 0.5));
    p.y = 68.51;
    assert(api->sample(&state, &p, &sample) && sample.contact == FPP_WAVE_OUTSIDE && sample.offset == 0.);
    p = {1,63,1,0,0,62,1};
    state.ocean_time = 1.;
    check(2.9550060052548544, 0.5649289128992658, 0.6492731737543946, -0.5092147574583333);
    assert(sample.force_y == 1. && sample.contact == FPP_WAVE_INSIDE);
    p = {1000012.5, 62, -1000041.75, 1000000, -1000000, 62, 0.25f};
    state.ocean_time = 98.125;
    check(-0.477966958729404, -0.3694685685680596, 0.8022925331743876, 0.4688493020714576);
    p = {345.25, 62, 160.75, 0, 0, 62, 0.75f};
    state.ocean_time = 12.;
    state.height_multiplier = 0.5f;
    state.horizontal_scale = 2.f;
    check(0.3133737741230041, 0.5773233353623918, 0.5487180345603749, 0.6046538555192074);
    p.weight = 0;
    assert(api->sample(&state, &p, &sample) && sample.height == 0.);
    p.weight = -1;
    sample.height = 42.;
    assert(!api->sample(&state, &p, &sample) && sample.height == 42.);
    assert(!api->sample(nullptr, &p, &sample) && !api->sample(&state, nullptr, &sample));
    p.weight = 1;
    p.x = std::numeric_limits<double>::quiet_NaN();
    assert(!api->sample(&state, &p, &sample) && sample.height == 42.);

    FppWaveStateV1 storm{};
    assert(api->initialize(&state) && api->initialize(&storm));
    assert(!api->advance(&state, -1, 0, 0) && !api->advance(&state, 1, 2, 0));
    assert(!api->advance(&state, 0, 0, -1) && state.ocean_time == 0);
    assert(api->advance(&state, 1., 0, 0) && api->advance(&storm, 0.25, 0, 0));
    assert(storm.speed_factor == state.speed_factor && near(storm.ocean_time * 4, state.ocean_time));
    for (int i=0; i<200; ++i) {
        assert(api->advance(&state, 0.05, 0, 0));
        assert(api->advance(&storm, 0.05, 1, 1));
    }
    assert(std::abs(state.speed_factor - 0.9) < 1e-6 && std::abs(state.height_factor - 0.7) < 1e-6);
    assert(std::abs(storm.speed_factor - 1.1) < 1e-6 && std::abs(storm.height_factor - 1.1) < 1e-6);
    p = {0,62,0,0,0,62,1};
    assert(api->sample(&storm, &p, &sample));
    auto run = [&] {
        for (int i=0; i<10000; ++i) {
            FppWaveSampleV1 out;
            assert(api->sample(&storm, &p, &out));
            assert(out.height == sample.height && out.normal_z == sample.normal_z);
        }
    };
    std::thread other(run);
    run();
    other.join();
    auto before = std::chrono::steady_clock::now();
    double sum = 0;
    for (int i=0; i<100000; ++i) {
        p.x = i * 0.125;
        assert(api->sample(&storm, &p, &sample));
        sum += sample.offset;
    }
    auto elapsed = std::chrono::steady_clock::now() - before;
    assert(std::isfinite(sum));
    disableBoats();
    assert(!fABsPhysicsPro_GetWaveApi(1));
    std::printf("Wave vectors, contact, weather, ABI and concurrency passed. 100k samples in %.2f ms.\n",
                std::chrono::duration<double, std::milli>(elapsed).count());
}
