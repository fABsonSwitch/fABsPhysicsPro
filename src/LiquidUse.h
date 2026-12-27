#pragma once
#include <cstdint>
#include <mutex>

namespace physics_pro::liquid {
// Native ActionWheel has signed deltas and no guaranteed button release.
// Zero disables capture. Remapped use always has the regular game-action path.
constexpr bool useMouseButton(int id) {return id==1 || id==2 || id==3 || id==5 || id==6;}

struct UseSample {
    unsigned presses{},cancelled{},duplicates{},overflow{};
    bool down{},held{},blocked{};
};

// The callback only updates this latch. All player, item and hit queries
// are performed on the level thread. Never queue a click across a menu,
// player or dimension change. A physical release rearms within the same tick.
class LiquidUse {
    std::mutex guard;
    uintptr_t player{},dimension{};
    UseSample pending{};
    bool pressed{},quarantine{};
public:
    static constexpr unsigned limit=8;

    void event(int data,bool cancelled) {
        std::lock_guard lock(guard);
        if(!player) return;
        if(data==0) {pressed=false;return;}
        if(data!=1) return;
        if(cancelled) {++pending.cancelled;return;}
        if(pressed) {++pending.duplicates;return;}
        pressed=true;
        if(pending.presses<limit) ++pending.presses;
        else ++pending.overflow;
    }

    UseSample sample(uintptr_t owner,uintptr_t world,bool gameplay,bool interact,bool requested) {
        std::lock_guard lock(guard);
        bool const same=player==owner && dimension==world && owner && world;
        if(!gameplay || !same) {
            pending={};
            pressed=false;
            quarantine=interact || requested || !gameplay;
        }
        player=gameplay && world ? owner : 0;
        dimension=player ? world : 0;
        auto result=pending;
        pending={};
        result.held=pressed || interact;
        result.down=result.presses || result.held || requested;
        if(result.presses || (player && !result.down)) quarantine=false;
        result.blocked=!player || quarantine;
        return result;
    }
    void clear() {sample(0,0,false,false,false);}
};
}
