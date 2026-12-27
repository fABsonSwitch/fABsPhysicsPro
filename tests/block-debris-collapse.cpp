#include "BlockDebrisCollapse.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::debris::collapse;
int main() {
    for(auto name:{"obsidian","bedrock","end_portal","minecraft:end_portal_frame","portal","water","lava","air",""})
        assert(!canFall(classify(name),Cell::Air));
    for(auto name:{"air","water","lava","web","minecraft:cobweb","flowing_water"})
        assert(canFall(Cell::Other,classify(name)));
    assert(!canFall(Cell::Other,Cell::Unknown));
    assert(!canFall(Cell::Other,Cell::Other));
    Pos const origin{};
    auto column=[](Pos p){return p[0]==0 && p[2]==0 && p[1]>=0 && p[1]<=3 ? Cell::Other:Cell::Air;};
    Plan chain(origin);
    auto start=chain.step(column);
    assert(start.rounds==1 && start.removals.size()==1 && start.checked==26);
    assert(start.removals[0].drop && start.removals[0].block[1]==1);
    for(int i=1;i<10;++i) assert(!chain.step(column).rounds);
    assert(chain.step(column).removals[0].block[1]==2);
    for(int i=11;i<20;++i) assert(!chain.step(column).rounds);
    assert(chain.step(column).removals[0].block[1]==3);
    Plan immediate(origin,{true,100,0,false});
    auto all=immediate.step(column);
    assert(all.removals.size()==3 && all.done && all.rounds==4);
    for(auto const& r:all.removals) assert(!r.drop);
    auto floating=[](Pos p){return p[1]==0?Cell::Other:Cell::Air;};
    Plan hard(origin,{true,2,10,true});
    auto clipped=hard.step(floating);
    assert(clipped.done && clipped.limited && hard.fallen()==2);
    Plan grouped(origin,{true,2,10,true,Limit::JavaGroup});
    auto ring=grouped.step(floating);
    assert(ring.done && ring.limited && grouped.fallen()==8);
    Plan solid(origin);
    assert(solid.step([](Pos){return Cell::Protected;}).done && solid.fallen()==0);
    Plan supported(origin);
    auto stable=supported.step([](Pos p){return p[0]==1 ? Cell::Other:Cell::Air;});
    assert(stable.done && !supported.fallen());
    assert(Plan(origin,{false}).done() && Plan(origin,{true,0}).done());
    assert(Plan({std::numeric_limits<int>::max(),0,0}).done());
    Plan bounded(origin,{true,100,0});
    assert(bounded.step(floating).limited && bounded.fallen()==100);
    std::puts("Dry-run collapse support, exclusion, timing, drops, chain and limit checks passed.");
}
