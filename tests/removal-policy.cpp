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
    PlayerDeaths deaths;
    assert(!deaths.pending(1,5) && !deaths.consume(1,5)); // first seen dead
    deaths.alive(1,5);
    deaths.alive(2,5);
    deaths.alive(0,5);
    assert(deaths.size()==2);
    assert(deaths.pending(1,6) && deaths.pending(1,6)); // a failed capture can retry
    assert(deaths.consume(1,6) && !deaths.consume(1,6) && !deaths.pending(1,7)); // one body per death
    assert(deaths.pending(2,6)); // other players are independent
    deaths.alive(1,30);
    assert(deaths.consume(1,31)); // the same ID after a respawn
    assert(deaths.pending(2,5+expiry) && !deaths.pending(2,6+expiry)); // died out of view
    deaths.prune(5+expiry);
    assert(deaths.size()==1);
    deaths.prune(6+expiry);
    assert(deaths.size()==0);
    deaths.alive(3,50);
    assert(!deaths.consume(3,61) && deaths.size()==0);
    for(uint64_t id=1;id<=capacity+5;++id) deaths.alive(id,70);
    assert(deaths.size()==capacity && !deaths.pending(capacity+1,70));
    deaths.alive(1,75);
    assert(deaths.pending(1,85) && !deaths.pending(2,85)); // refresh works when full
    deaths.clear();
    assert(deaths.size()==0);
    std::cout<<"Removal defaults, PvP, visibility, range, snapshot expiry and player deaths passed\n";
}
