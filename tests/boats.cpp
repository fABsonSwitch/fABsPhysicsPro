#include "BoatApi.h"
#include "BoatRegistry.h"
#include "Wake.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>

using namespace physics_pro;
void checkApi() {
    static_assert(sizeof(FppBoatApiV1) == 32);
    assert(!fABsPhysicsPro_GetBoatApi(1));
    enableBoats();
    assert(!fABsPhysicsPro_GetBoatApi(0) && !fABsPhysicsPro_GetBoatApi(2));
    auto api = fABsPhysicsPro_GetBoatApi(FPP_BOAT_ABI_V1);
    assert(api && api->version == 1 && api->size == sizeof(*api));
    assert(api->classify("minecraft:boat") == FPP_BOAT_VANILLA);
    assert(api->classify("minecraft:chest_boat") == FPP_BOAT_VANILLA);
    assert(!api->classify(nullptr) && !api->classify("minecraft:minecart"));
    assert(!api->register_type(nullptr));
    for (auto id : {"", ":id", "id:", "abc", "bad:name:x", "bad:X", "minecraft:boat", "minecraft:custom", "a:b c"})
        assert(!api->register_type(id));
    char id[] = "test:small_boat";
    auto h = api->register_type(id);
    id[0] = 'x';
    assert(h && hasCustomBoats() && customBoat("test:small_boat"));
    assert(api->classify("test:small_boat") == FPP_BOAT_CUSTOM);
    assert(!api->register_type("test:small_boat") && !api->unregister_type(0));
    assert(api->unregister_type(h) && !api->unregister_type(h) && !hasCustomBoats());
    auto h2 = api->register_type("test:small_boat");
    assert(h2 && h2 != h);
    disableBoats();
    assert(!api->classify("minecraft:boat") && !api->register_type("test:small_boat"));
    assert(!hasCustomBoats() && !fABsPhysicsPro_GetBoatApi(1));
    enableBoats();
    assert(!api->unregister_type(h2) && !customBoat("test:small_boat"));
    std::atomic_uint wins{};
    auto registerOnce = [&] { if (api->register_type("test:race")) ++wins; };
    std::thread a(registerOnce), b(registerOnce);
    a.join();
    b.join();
    assert(wins == 1);
    disableBoats();
}

bool near(double x, double y) { return std::abs(x-y) < 1e-9; }

void checkWake() {
    WakeInput boat{{0,3,0}, {-1,3,0}, {0,1,0.25}, {0,0,1}, 0, 0.125, true, false};
    auto simulate = [&](double sample = 0.5) {
        std::vector<Splash> result;
        emitWake(boat, [=] { return sample; }, [&](Splash p){ result.push_back(p); });
        return result;
    };
    auto p = simulate();
    assert(p.size() == 18);
    for (unsigned i = 0; i < p.size(); ++i) {
        assert(near(p[i].position.y, 3.575) && near(p[i].position.z, 0.5));
        assert(near(p[i].position.x, i < 5 ? 0.6 : i < 10 ? -0.6 : 0.));
        assert(near(p[i].velocity.x, i < 5 ? 0.04 : i < 10 ? -0.01 : 0.));
        assert(near(p[i].velocity.y, 0.1));
        assert(near(p[i].velocity.z, i < 10 ? 0. : 0.2875));
    }
    boat.yawDegrees = 90;
    boat.forward = {-1,0,0};
    p = simulate();
    assert(near(p[0].position.x, -0.5) && near(p[0].position.z, 0.6));
    assert(near(p[5].velocity.z, -0.01) && near(p[17].velocity.x, -0.2875));
    boat.previous.x = -0.1;
    assert(simulate(0.1).empty() && simulate(0.09).size() == 18);
    boat.previous.x = -0.099;
    assert(simulate(0.).empty());
    boat.previous = {0,100,0};
    assert(simulate(0.).empty());
    boat.previous = {0,0,1};
    boat.inPhysicsAir = true;
    assert(simulate().empty());
    boat.inPhysicsAir = false;
    boat.inWater = false;
    assert(simulate().empty());
}

int main() {
    checkApi();
    checkWake();
    std::puts("Passed boat ABI, ownership, lifecycle, concurrency and wake checks.");
}
