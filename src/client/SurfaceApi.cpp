#define FPP_BUILDING_SURFACE
#include "WeatherScene.h"
#include "BoatApi.h"
#include <mutex>

namespace physics_pro {
namespace {
std::mutex guard;
FppSurfaceFrameV1 frame{};
bool available=false;
uint32_t readSurface(FppSurfaceFrameV1* out) {
    if(!out) return 0;
    std::lock_guard lock(guard);
    if(!available) return 0;
    out->sequence=frame.sequence;
    out->particle_count=frame.particle_count;
    out->ripple_count=frame.ripple_count;
    std::copy_n(frame.particles,frame.particle_count,out->particles);
    std::copy_n(frame.ripples,frame.ripple_count,out->ripples);
    return 1;
}
constexpr FppSurfaceApiV1 table{sizeof(FppSurfaceApiV1),FPP_SURFACE_ABI_V1,readSurface};
}
void publishSurface(WeatherScene const& scene) {
    std::lock_guard lock(guard);
    scene.collect(frame);
    ++frame.sequence;
    available=true;
}
void clearSurface() {
    std::lock_guard lock(guard);
    available=false;
}
}
extern "C" FppSurfaceApiV1 const* fABsPhysicsPro_GetSurfaceApi(uint32_t version) {
    return version==FPP_SURFACE_ABI_V1 && fABsPhysicsPro_GetBoatApi(FPP_BOAT_ABI_V1)
         ? &physics_pro::table : nullptr;
}
