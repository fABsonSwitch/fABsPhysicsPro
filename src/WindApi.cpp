#define FPP_BUILDING_WIND
#include "WindDomain.h"
#include "BoatApi.h"
#include <mutex>
namespace physics_pro {
namespace {
uint32_t sample(FppWindQueryV1 const* q,FppWindSampleV1* out) {
    auto unit=[](float v){return v>=0.f && v<=1.f;};
    if(!q || !out || q->reserved || !unit(q->partial_tick) || !unit(q->rain) || !unit(q->thunder)) return 0;
    auto const direction=overworldWind().direction(q->block_x,q->block_y,q->tick,q->partial_tick);
    *out=windSample(direction,q->tick,windStrength({},q->rain,q->thunder),q->partial_tick);
    return 1;
}
#ifdef LL_PLAT_C
std::mutex guard;
bool available=false;
FppCameraWindV1 current{};
uint32_t camera(FppCameraWindV1* out) {
    if(!out) return 0;
    std::lock_guard lock(guard);
    if(!available) return 0;
    *out=current;
    return 1;
}
#else
constexpr auto camera=nullptr;
#endif
constexpr FppWindApiV1 table{sizeof(FppWindApiV1),FPP_WIND_ABI_V1,sample,camera};
}
#ifdef LL_PLAT_C
void publishWind(FppCameraWindV1 const& sample) {
    std::lock_guard lock(guard);
    current=sample;
    available=true;
}
void clearWind() {
    std::lock_guard lock(guard);
    available=false;
}
#endif
}

extern "C" FppWindApiV1 const* fABsPhysicsPro_GetWindApi(uint32_t version) {
    return version==FPP_WIND_ABI_V1 && fABsPhysicsPro_GetBoatApi(FPP_BOAT_ABI_V1)
         ? &physics_pro::table : nullptr;
}
