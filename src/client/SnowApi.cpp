#define FPP_BUILDING_SNOW
#include "SnowTracks.h"
#include "BoatApi.h"
#include <mutex>

namespace physics_pro {
namespace {
std::mutex guard;
std::vector<FppSnowBlockV1> snapshot;
uint64_t revision=0;

uint32_t copySnow(FppSnowBlockV1* out, uint32_t capacity, uint64_t* sequence) {
    std::lock_guard lock(guard);
    if(sequence) *sequence=revision;
    if(out && capacity>=snapshot.size()) std::copy(snapshot.begin(),snapshot.end(),out);
    return uint32_t(snapshot.size());
}
constexpr FppSnowApiV1 table{sizeof(FppSnowApiV1),FPP_SNOW_ABI_V1,copySnow};
}
void publishSnow(std::vector<FppSnowBlockV1>& records) {
    std::lock_guard lock(guard);
    snapshot.swap(records);
    ++revision;
}
void clearSnow() {
    std::lock_guard lock(guard);
    snapshot.clear();
    ++revision;
}
}

extern "C" FppSnowApiV1 const* fABsPhysicsPro_GetSnowApi(uint32_t version) {
    return version==FPP_SNOW_ABI_V1 && fABsPhysicsPro_GetBoatApi(FPP_BOAT_ABI_V1)
        ? &physics_pro::table : nullptr;
}
