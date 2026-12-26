#define FPP_BUILDING_POSES
#include "BoatPose.h"
#include "BoatApi.h"
#include <mutex>

namespace physics_pro {
namespace {
std::mutex guard;
std::vector<PoseFrame> snapshot;

uint32_t readPose(uint64_t runtimeId, float partial, FppBoatPoseV1* out) {
    if (!runtimeId || !out || !(partial >= 0 && partial <= 1)) return 0;
    std::lock_guard lock(guard);
    auto i = std::lower_bound(snapshot.begin(), snapshot.end(), runtimeId,
                              [](PoseFrame const& frame, uint64_t id){return frame.id < id;});
    if (i == snapshot.end() || i->id != runtimeId) return 0;
    auto interpolate = [partial](double before, double now) { return before + partial * (now - before); };
    auto value = i->current;
    value.y_offset = interpolate(i->previous.y_offset, value.y_offset);
    value.roll = interpolate(i->previous.roll, value.roll);
    value.pitch = interpolate(i->previous.pitch, value.pitch);
    *out = value;
    return 1;
}
constexpr FppBoatPoseApiV1 table{sizeof(FppBoatPoseApiV1), FPP_BOAT_POSE_ABI_V1, readPose};
}

void publishPoses(std::vector<PoseFrame>& next) {
    std::sort(next.begin(), next.end(), [](auto const& a, auto const& b){return a.id < b.id;});
    std::lock_guard lock(guard);
    snapshot.swap(next);
}

void clearPoses() {
    std::lock_guard lock(guard);
    snapshot.clear();
}
}

extern "C" FppBoatPoseApiV1 const* fABsPhysicsPro_GetBoatPoseApi(uint32_t version) {
    return version == FPP_BOAT_POSE_ABI_V1 && fABsPhysicsPro_GetBoatApi(FPP_BOAT_ABI_V1)
               ? &physics_pro::table : nullptr;
}
