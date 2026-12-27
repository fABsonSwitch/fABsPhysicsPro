#pragma once
#include <atomic>
#include <cstdint>

namespace physics_pro::debris::grab {
constexpr int escapeCode=27;
constexpr bool validKey(int code) {
    return code==0 || (code>=8 && code<=254 && code!=escapeCode);
}
struct Press {
    uint64_t generation{};
    bool held{};
    bool first{},tap{};
};
// One level sample may consume the latest short press after release.
// Coalesce several completed taps between samples. Never replay stale grabs.
class Button {
    static constexpr uint64_t held=1,blocked=2,pending=4,armed=8,step=16;
    std::atomic_uint64_t bits{};
    int const key;
public:
    explicit Button(int code):key(validKey(code)?code:0) {}
    void cancel(bool disarm=false) {
        auto value=bits.load();
        for(;;) {
            auto next=value&~pending;
            if(disarm) next&=~armed;
            if(value&held) next|=blocked;
            if(bits.compare_exchange_weak(value,next)) return;
        }
    }
    void allow(bool enabled) {
        if(enabled) bits.fetch_or(armed);
        else cancel(true);
    }
    bool wantsEvent(bool down) const {
        return (bits.load()&(down?armed:held))!=0;
    }
    void event(int code,bool down,bool cancelled) {
        if(!key) return;
        if(code==escapeCode && down) {cancel();return;}
        if(code!=key) return;
        if(!down) {bits.fetch_and(~(held|blocked|(cancelled?pending:0)));return;}
        auto value=bits.load();
        while(!(value&held)) {
            auto const next=((value&~pending)+step)|held|((cancelled || !(value&armed))?blocked:pending);
            if(bits.compare_exchange_weak(value,next)) return;
        }
    }
    Press read() {
        auto const value=bits.fetch_and(~pending);
        bool const ready=(value&(armed|blocked))==armed;
        bool const edge=ready && (value&pending);
        return {value/step,ready && (value&(held|pending)),edge,edge && !(value&held)};
    }
};
}
