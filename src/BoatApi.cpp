#define FPP_BUILDING_API
#include "BoatApi.h"
#include "BoatRegistry.h"
#include <atomic>
#include <map>
#include <mutex>
#include <string>

namespace physics_pro {
namespace {
struct Registry {
    std::mutex lock;
    std::map<std::string, uint64_t, std::less<>> types;
    uint64_t next = 1;
    std::atomic_bool custom{false};
    bool enabled = false;
};

Registry& registry() {
    static Registry state;
    return state;
}

bool validId(std::string_view id) {
    auto i = id.find(':');
    if (i == 0 || i == id.npos || i + 1 == id.size() || id.starts_with("minecraft:")) return false;
    constexpr auto chars = "abcdefghijklmnopqrstuvwxyz0123456789_.-";
    return id.substr(0, i).find_first_not_of(chars) == id.npos &&
           id.substr(i + 1).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-/") == id.npos;
}

uint64_t registerType(char const* raw) noexcept {
    try {
        if (!raw || !validId(raw)) return 0;
        auto& state = registry();
        std::lock_guard guard(state.lock);
        if (!state.enabled || !state.next || !state.types.emplace(raw, state.next).second) return 0;
        state.custom = true;
        return state.next++;
    } catch (...) { return 0; }
}

uint32_t unregisterType(uint64_t handle) noexcept {
    auto& state = registry();
    std::lock_guard guard(state.lock);
    for (auto i = state.types.begin(); i != state.types.end(); ++i) {
        if (i->second == handle) {
            state.types.erase(i);
            state.custom = !state.types.empty();
            return 1;
        }
    }
    return 0;
}

uint32_t classify(char const* raw) noexcept {
    if (!raw) return FPP_BOAT_NONE;
    auto& state = registry();
    std::lock_guard guard(state.lock);
    if (!state.enabled) return FPP_BOAT_NONE;
    std::string_view id(raw);
    if (id == "minecraft:boat" || id == "minecraft:chest_boat") return FPP_BOAT_VANILLA;
    return state.types.contains(id) ? FPP_BOAT_CUSTOM : FPP_BOAT_NONE;
}
constexpr FppBoatApiV1 api{sizeof(FppBoatApiV1), FPP_BOAT_ABI_V1, registerType, unregisterType, classify};
}

void enableBoats() {
    auto& state = registry();
    std::lock_guard guard(state.lock);
    state.enabled = true;
}

void disableBoats() {
    auto& state = registry();
    std::lock_guard guard(state.lock);
    state.enabled = false;
    state.types.clear();
    state.custom = false;
}

bool hasCustomBoats() { return registry().custom; }

bool customBoat(std::string_view id) {
    auto& state = registry();
    std::lock_guard guard(state.lock);
    return state.types.contains(id);
}
}

extern "C" FppBoatApiV1 const* fABsPhysicsPro_GetBoatApi(uint32_t version) {
    using namespace physics_pro;
    auto& state = registry();
    std::lock_guard guard(state.lock);
    return version == FPP_BOAT_ABI_V1 && state.enabled ? &api : nullptr;
}
