#include "BlockDebrisCollapse.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace physics_pro::debris::collapse;
struct Round {unsigned count;uint32_t sequence;};
// Captured with Java 26.4's JOML 1.10.9 and fastutil 8.5.19. Compare the
// rolling coordinate sequence after every wave including the terminal wave.
static void compare(Pos origin,int layers,unsigned cap,std::initializer_list<Round> rounds) {
    auto occupied=[=](Pos p) {
        int x=p[0]-origin[0],y=p[1]-origin[1],z=p[2]-origin[2];
        if(x<=-10 || x>=10 || z<=-10 || z>=10 || y<0 || y>=layers) return Cell::Air;
        return layers==1 || (5*x+9*y+7*z)%5!=0 ? Cell::Other : Cell::Air;
    };
    Plan plan(origin,{true,cap,1,true,Limit::JavaGroup});
    uint32_t sequence=1;
    for(auto expected:rounds) {
        assert(!plan.done());
        auto batch=plan.step(occupied);
        assert(batch.rounds==1 && batch.removals.size()==expected.count);
        for(auto const& removal:batch.removals) {
            auto p=removal.block;
            sequence=31u*sequence+29791u+961u*uint32_t(p[0])+31u*uint32_t(p[1])+uint32_t(p[2]);
        }
        assert(sequence==expected.sequence);
        assert(batch.limited==(plan.fallen()>cap));
    }
    assert(plan.done());
}
int main() {
    compare({0,0,0},1,100,{
        {8,0xF9A75601u},{16,0x6AEE0467u},{24,0xE7CC0C91u},{32,0x77FB76A1u},{21,0xC078AB5Au}});
    compare({-806,101,-4586},1,100,{
        {8,0xCAF49B81u},{16,0x5D6967C5u},{24,0xA89ADAB5u},{32,0x81A58435u},{21,0x1DA13E53u}});
    compare({611,72,-3552},3,4000,{
        {15,0x2B7BAA32u},{45,0x59A4FC0Au},{39,0xF00CFD74u},{73,0xA680DF75u},{84,0x6C408A1Fu},
        {95,0x20282737u},{118,0x7945421Fu},{141,0x614DBCC0u},{151,0xF3663C5Cu},{0,0xF3663C5Cu}});
    compare({-29000273,-32,28004273},4,1000,{
        {15,0x4B040B17u},{45,0xF2AE9806u},{88,0x2EF76FABu},{72,0xDC25AC2Cu},{89,0xAB949177u},
        {116,0xE12F1BEEu},{151,0x916C5210u},{171,0xFF4DE1FEu},{192,0xC80B3B97u},{5,0xEA2B5EA8u},
        {1,0xDFC8F206u},{1,0x9DDDC6A7u},{1,0xA2638265u},{1,0x2E953AA6u},{1,0x289A86C4u},{0,0x289A86C4u}});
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
