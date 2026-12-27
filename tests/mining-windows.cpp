#include "MiningWindows.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::debris::mining::probe;
int main() {
    Windows windows;
    assert(!windows.top(1));
    assert(windows.enter(1,{3603,Directed,-12.15,71.,.99}));
    assert(windows.top(1)->matches(-13,71,0));
    assert(!windows.top(1)->matches(-12,71,0));
    windows.top(1)->withUv=true;
    assert(windows.enter(1,{2001,Destroy,-4.,70.,2.}));
    assert(!windows.top(1)->withUv && windows.top(1)->group==Destroy);
    assert(windows.enter(1,{2002,Outside,-4.,70.,2.}));
    assert(!windows.top(1)->matches(-4,70,2) && windows.top(1)->group==Outside);
    assert(windows.exit(1,2002) && windows.top(1)->matches(-4,70,2));
    assert(windows.exit(1,2001) && windows.top(1)->withUv);
    assert(windows.exit(1,3603) && !windows.top(1));
    assert(!windows.exit(1,3603));
    assert(windows.enter(1,{2014,Generic}));
    assert(windows.enter(1,{2021,Silent}));
    assert(!windows.exit(1,2014) && !windows.top(1));
    for(int i=0;i<8;++i)assert(windows.enter(2,{i,Directed}));
    assert(!windows.enter(2,{9,Destroy}) && !windows.top(2));
    assert(!windows.enter(2,{10,Generic}) && !windows.top(2));
    assert(windows.exit(2,10) && !windows.top(2));
    assert(windows.exit(2,9) && windows.top(2)->event==7);
    assert(!windows.top(3));
    assert(windows.enter(3,{2021,Silent}));
    assert(!windows.exit(2,7) && !windows.top(2) && windows.top(3)->group==Silent);
    assert(windows.exit(3,2021) && !windows.top(3));
    assert(windows.enter(4,{2014,Generic,std::numeric_limits<double>::quiet_NaN()}));
    assert(!windows.top(4)->matches(0,0,0));
    std::puts("Mining event nesting, matching, overflow, reset and dimension transitions passed.");
}
