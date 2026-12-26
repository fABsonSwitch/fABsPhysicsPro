// Portable DLL boundary fixture. No game, loader, hook or native mod lifecycle code.
#include "BoatRegistry.h"
#include "BoatWater.h"

namespace {
physics_pro::BoatWater world;
}

extern "C" __declspec(dllexport) void testSetEnabled(uint32_t enabled) {
    if (enabled) physics_pro::enableBoats();
    else {
        physics_pro::clearPoses();
        physics_pro::disableBoats();
        world = {};
    }
}

extern "C" __declspec(dllexport) void testTick(uint64_t id, char const* type) {
    auto api = fABsPhysicsPro_GetWaveApi(FPP_WAVE_ABI_V1);
    if (!api) return;
    world.begin(1, api, 0.f, 0.f);
    if (type && physics_pro::customBoat(type)) {
        physics_pro::WakeInput boat{{0.,62.9,0.}, {0.,62.9,-0.25}, {0.,0.,0.25}, {0.,0.,1.}, 0.,0.,true,false};
        world.update(id, boat, 62, [](int,int,int){return 8;});
    }
    world.finish();
}
