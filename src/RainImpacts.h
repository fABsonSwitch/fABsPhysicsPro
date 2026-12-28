#pragma once
#include <bitset>
#include <cmath>

namespace physics_pro {
// A weather batch covers a 14-block radius. One bit per water column
// prevents coincident impacts from stacking native particle emitters.
class RainImpacts {
    std::bitset<32*32> used;
    int left;
public:
    explicit RainImpacts(int limit) : left(limit) {}
    bool take(double x,double z) {
        if (left<=0 || !(std::abs(x)<=30000100 && std::abs(z)<=30000100)) return false;
        auto const cell=[](double v) {return static_cast<unsigned>(int(std::floor(v))) & 31u;};
        auto const key=cell(x)+32u*cell(z);
        if(used[key]) return false;
        used.set(key);
        --left;
        return true;
    }
};
}
