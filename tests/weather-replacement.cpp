#include "WeatherReplacement.h"
#include <array>
#include <cassert>
#include <vector>
#include <iostream>

struct Weather {
    enum class PrecipitationType {Rain, Snow, Plankton, RedSpores, BlueSpores, Ash, WhiteAsh};
    struct Params {float fAlpha=0.9f,speed=3.f;};
    std::array<Params,7> values{};
    std::array<Params,7>* mParams=&values;
    float mDensityRain=0.8f,mDensitySnow=0.7f,mDensityPlankton=0.1f;
};

int main() {
    physics_pro::WeatherReplacement token{};
    Weather view;
    assert(!token.apply(view,0,0,0));
    token={1,100,2,false};
    assert(!token.apply(view,1,2,100));
    token.complete=true;
    assert(!token.apply(view,1,1,100));
    assert(!token.apply(view,2,2,100));
    assert(!token.apply(view,1,2,99));
    assert(!token.apply(view,1,2,1101));
    assert(view.mDensityRain==0.8f && view.mDensitySnow==0.7f);
    for(auto const& v:view.values) assert(v.fAlpha==0.9f && v.speed==3.f);
    assert(token.apply(view,1,2,1100));
    assert(view.mDensityRain==0.f && view.mDensitySnow==0.f && view.mDensityPlankton==0.1f);
    for(unsigned i=0;i<view.values.size();++i) {
        assert(view.values[i].fAlpha==(i<2?0.f:0.9f) && view.values[i].speed==3.f);
    }
    std::vector<int> drops{1,2,3};
    assert(!token.removeSplashes(drops,1,0,120));
    token.view=20;
    assert(!token.removeSplashes(drops,2,20,120));
    assert(!token.removeSplashes(drops,1,21,120));
    assert(!token.removeSplashes(drops,1,20,1101));
    assert(token.removeSplashes(drops,1,20,120)==3 && drops.empty());
    Weather next;
    token={};
    assert(!token.apply(next,1,2,1100) && next.mDensityRain==0.8f);
    std::cout<<"Weather replacement world, subclient, expiry and layer isolation passed\n";
}
