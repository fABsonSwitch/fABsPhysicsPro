#include "RemovalPolicy.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace physics_pro::ragdoll::removal;
int main() {
    for(bool pvp:{false,true}) for(bool special:{false,true}) {
        assert(eligible(pvp,special,true,false,1599.99)==(pvp || special));
        assert(!eligible(pvp,special,true,false,1600.));
        assert(!eligible(pvp,special,true,false,1601.));
        assert(!eligible(pvp,special,false,false,1.));
        assert(!eligible(pvp,special,true,true,1.));
        assert(!eligible(pvp,special,true,false,NAN));
    }
    assert(fresh(10,0) && !fresh(11,0) && !fresh(0,1));
    std::cout<<"Removal defaults, PvP, visibility, range and snapshot expiry passed\n";
}
