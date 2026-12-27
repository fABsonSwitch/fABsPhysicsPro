#pragma once
#include "HardwareCapture.h"
#include <map>

namespace physics_pro::hardware::client {
struct SignFrame {
    uintptr_t dimension{};
    std::map<vegetation::Key,capture::SignDraw> poses;
};
bool enableSigns();
bool disableSigns();
void publishSigns(std::shared_ptr<SignFrame const> next);
} // namespace physics_pro::hardware::client
