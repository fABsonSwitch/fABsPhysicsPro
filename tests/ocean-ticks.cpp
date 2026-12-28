#include "SurfaceClock.h"
#include <cassert>

int main() {
    physics_pro::OceanTicks clock;
    assert(clock.sample(23999,500)==23999);
    assert(clock.sample(23999,501)==0);
    assert(clock.sample(23999,501)==0);
    assert(clock.sample(6000,502)==1);
    assert(clock.sample(6000,505)==4);
    assert(clock.sample(6001,900)==5);
    assert(clock.sample(6002,100)==6);
    for(int i=1;i<=24000;++i) assert(clock.sample(6002,100+i)==(6+i)%24000);
}
