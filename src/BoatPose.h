#pragma once
#include "BoatPoseApi.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace physics_pro {
struct Tilt {
    double angle{}, velocity{};
    void step(double target, bool airborne) {
        constexpr double limit = 130. * std::numbers::pi / 180.;
        double const factor = 1. - std::pow(std::min(1., std::abs(angle)/limit), 3.);
        if (!airborne) velocity += (target - angle) * 0.2;
        velocity *= (airborne ? 0.95 : 0.6) * factor;
        angle += velocity;
    }
};

struct PoseFrame {
    uint64_t id{};
    FppBoatPoseV1 previous{}, current{};
};

void publishPoses(std::vector<PoseFrame>& next);
void clearPoses();
}
