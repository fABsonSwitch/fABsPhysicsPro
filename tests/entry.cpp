#include "WaterEntry.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>
#include <vector>
using namespace physics_pro;

void contacts() {
    WaterContacts tracker;
    tracker.begin(1);
    assert(!tracker.observe(0, true));
    assert(!tracker.observe(1, true)); // already in water on join
    assert(!tracker.observe(2, false));
    tracker.finish();
    tracker.begin(1);
    assert(!tracker.observe(1, true));
    assert(tracker.observe(2, true));
    assert(!tracker.observe(2, true)); // duplicate
    tracker.finish();
    tracker.begin(1);
    assert(!tracker.observe(1, false));
    assert(!tracker.observe(2, false));
    tracker.finish();
    tracker.begin(1);
    assert(tracker.observe(1, true)); // fresh entry
    tracker.finish(); // ID 2 no longer loaded
    tracker.begin(1);
    assert(!tracker.observe(2, true));
    assert(!tracker.observe(1, false));
    tracker.finish();
    tracker.begin(2);
    assert(!tracker.observe(1, true)); // world changed
    tracker.finish();
}

void impacts() {
    assert(!waterImpact(0.249999).count);
    assert(!waterImpact(std::numeric_limits<double>::infinity()).count);
    assert(!waterImpact(std::numeric_limits<double>::quiet_NaN()).count);
    assert(waterImpact(-0.25).count == 15 && waterImpact(0.25).count == 15);
    assert(waterImpact(1.05).count == 42);
    assert(std::abs(waterImpact(1.05).strength - 0.2875) < 1e-10);
    assert(waterImpact(-2.).count == 75 && waterImpact(-3.).strength == 0.5);
    std::vector<Splash> particles;
    int samples = 0;
    emitEntry({1,2,3}, -2., [&]{ ++samples; return 0.5; }, [&](Splash p){ particles.push_back(p); });
    assert(samples == 75*8 && particles.size() == 75);
    double radius = 0.4 + 0.6*std::sqrt(0.5);
    for (size_t i = 0; i < particles.size(); ++i) {
        auto const& p = particles[i];
        assert(std::abs(p.position.x - (1 - radius*0.25)) < 1e-10);
        assert(std::abs(p.position.y - 2.2) < 1e-10 && std::abs(p.position.z - 3.) < 1e-10);
        assert(std::abs(p.velocity.x + radius*0.1) < 1e-10 && std::abs(p.velocity.z) < 1e-10);
        double expected = 0.18 * (0.65 + 0.55*std::sqrt(0.5));
        if (i % 3 == 0) expected *= 1.25;
        assert(std::abs(p.velocity.y - expected) < 1e-10);
    }
}

int main() {
    contacts();
    {
        WaterContacts boat;
        double speed=0.;
        auto step=[&](double height,bool wet) {
            boat.begin(1);
            bool edge=boat.observe(5,wet,false,height,&speed);
            boat.finish();
            return edge;
        };
        assert(!step(65.,false) && !step(64.,false));
        assert(step(62.9,true) && std::abs(speed+1.1)<1e-6);
        assert(!step(62.8,true));
        speed=0.;
        assert(!step(78.,false) && step(61.,true) && speed==0.);
        assert(!step(65.,false) && !step(64.,false));
        speed=-.81;
        assert(step(63.,true) && speed==-.81);
        assert(!step(69.,false) && !step(68.9,false));
        speed=0.;
        assert(step(62.9,true) && speed==0.);
    }
    impacts();
    WaterContacts tracker;
    int entries = 0;
    auto const start = std::chrono::steady_clock::now();
    for (int tick = 0; tick < 1000; ++tick) {
        tracker.begin(1);
        for (int id = 1; id <= 1000; ++id) entries += tracker.observe(id, tick % 2 != 0);
        tracker.finish();
    }
    auto const elapsed = std::chrono::steady_clock::now() - start;
    assert(entries == 500000);
    std::printf("Passed water contact and impact tests. Synthetic registry only, 1M observations in %.1f ms.\n",
                std::chrono::duration<double, std::milli>(elapsed).count());
}
