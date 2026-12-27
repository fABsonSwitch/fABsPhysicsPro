#include "BurningDebris.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace physics_pro;
    using namespace smoke;
    BurningDebris state;
    std::vector<Source> output;
    std::vector<debris::Body> bodies(2);
    for(unsigned i=0;i<2;++i) {
        auto& b=bodies[i];b.id=i+1;b.flammable=i==0;b.collision=debris::mesh::cube();
        b.position={.5,.5,.5};b.size={1,1,1};b.velocity={4,0,0};b.life=3;
    }
    auto run=[&](Heat heat){
        output.clear();
        state.collect(bodies,output,[=](int x,int y,int z){return x==1 && y==0 && z==0?heat:Heat::Clear;});
    };
    run(Heat::Fire);assert(output.size()==1 && !output[0].soul && output[0].velocity.x==.2);
    run(Heat::Clear);assert(output.size()==1 && state.ignited==1);
    run(Heat::Soul);assert(output.size()==1 && output[0].soul);
    run(Heat::Water);assert(output.empty() && state.extinguished==1);
    run(Heat::Lava);assert(output.size()==1 && !output[0].soul);
    bodies.front().id=7;run(Heat::Clear);assert(output.empty());
    bodies.front().transientParticle=true;run(Heat::Fire);assert(output.empty());
    std::cout<<"Burning debris ignition, carry, soul fire, water, lava, retirement and exclusions passed\n";
}
