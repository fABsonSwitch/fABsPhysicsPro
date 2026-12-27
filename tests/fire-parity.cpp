// Stock fire is hidden only while its replacement is drawing.
#undef NDEBUG
#include "Fire.h"
#include <cassert>
#include <iostream>
using namespace physics_pro::flames;
namespace smoke=physics_pro::smoke;

int main() {
    Cell const one[]{{-1,64,-17}},two[]{{5,64,5},{-1,64,-17}};
    std::vector<Cell> touched;
    auto touch=[&](Cell c){touched.push_back(c);};
    StockGate gate;
    auto run=[&](std::span<Cell const> cells,bool drawing,unsigned count) {
        bool changed=false;
        while(count--) changed=gate.update(cells,drawing,touch);
        return changed;
    };

    // Nothing is hidden before the flames have drawn, or on a brief success.
    assert(!run(one,false,200) && gate.hidden().empty() && touched.empty());
    run(one,true,StockGate::confirm-1);
    assert(gate.hidden().empty());
    run(one,false,1);
    run(one,true,StockGate::confirm-1);
    assert(gate.hidden().empty() && touched.empty());
    assert(run(one,true,1) && gate.hidden()==std::vector<Cell>(one,one+1));
    assert(touched.size()==1 && touched[0]==one[0]);
    // A steady state requests no further meshes.
    assert(!run(one,true,500) && touched.size()==1);

    // Each fire is independent. The snapshot stays sorted for lookup.
    run(two,true,StockGate::confirm);
    auto const both=gate.hidden();
    assert(both.size()==2 && std::is_sorted(both.begin(),both.end()) && touched.size()==2);
    run(one,true,StockGate::grace);
    assert(gate.hidden()==std::vector<Cell>(one,one+1) && touched.size()==3 && touched[2]==two[0]);

    // A short stall is tolerated. A lasting failure restores the stock model.
    run(one,false,StockGate::grace-1);
    run(one,true,1);
    assert(gate.hidden().size()==1 && touched.size()==3);
    run(one,false,StockGate::grace-1);
    assert(gate.hidden().size()==1);
    assert(run(one,false,1) && gate.hidden().empty() && touched.size()==4);
    // It can recover, and an explicit release reports each hidden block once.
    run(one,true,StockGate::confirm);
    assert(gate.hidden().size()==1);
    touched.clear();
    gate.release(touch);
    gate.release(touch);
    assert(gate.hidden().empty() && touched.size()==1);

    // Only fires that own live flames qualify.
    smoke::Settings air;
    auto clear=[](Vec){return false;};
    Source const fire{Kind::Fire,{0,0,0}},soul{Kind::SoulFire,{4,0,0}};
    Source const camp{Kind::Campfire,{8,0,0}},distant{Kind::Fire,{500,0,0}};
    Source const actor{Kind::BurningActor,{0,0,0},{},7,{.3,.9,.3}};
    Source const all[]{fire,soul,camp,distant,actor};
    Domain world;
    assert(!world.covers(fire));
    world.tick({},all,air,false,clear);
    assert(world.covers(fire) && world.covers(soul));
    assert(!world.covers(camp) && !world.covers(distant) && !world.covers(actor));
    // A source that was not simulated this tick is no longer covered, even
    // though its last flames are still fading.
    Source const rest[]{soul};
    world.tick({},rest,air,false,clear);
    assert(!world.covers(fire) && world.covers(soul));
    world.clear();
    assert(!world.covers(soul));

    world.settings.fireParticleAmount=0;
    for(int i=0;i<20;++i) world.tick({},all,air,false,clear);
    assert(!world.covers(fire));
    world.settings={};
    world.settings.fireVfx=false;
    for(int i=0;i<20;++i) world.tick({},all,air,false,clear);
    assert(!world.covers(fire));
    // A full particle budget leaves later fires with their stock model.
    world.clear();
    world.settings={};
    world.settings.fireParticleLimit=25;
    Source const pair[]{fire,soul};
    world.tick({},pair,air,false,clear);
    assert(world.covers(fire) && !world.covers(soul));
    std::cout<<"Stock fire gate passed\n";
}
