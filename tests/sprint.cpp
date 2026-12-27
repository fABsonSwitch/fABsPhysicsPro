#include "SprintParticle.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <random>
using namespace physics_pro;
int main() {
    SprintBody runner{{-0.25,64.,-1.25},0.6,true,true,true,false,false,false};
    GroundPoint g{};
    DebrisConfig config;
    Vector const view = runner.feet;
    assert(eligible(runner,view,config,g) && g.x == -1 && g.y == 63 && g.z == -2);
    assert(!eligible(runner,{view.x+96.,view.y,view.z},config,g));
    assert(eligible(runner,{view.x+95.999,view.y,view.z},config,g));
    assert(!eligible(runner,{view.x,view.y+96.,view.z},config,g));
    assert(!eligible(runner,{view.x,view.y,view.z+96.},config,g));
    for (bool* flag : {&runner.sprinting, &runner.grounded, &runner.moving, &runner.submerged,
                      &runner.passenger, &runner.spectator, &config.sprintingPhysicsParticles}) {
        *flag = !*flag;
        assert(!eligible(runner,view,config,g));
        *flag = !*flag;
    }
    config.blockPhysicsRange = 0.;
    assert(!eligible(runner,view,config,g));
    config.blockPhysicsRange = 96.;
    assert(!eligible(runner,{NAN,0,0},config,g));
    auto bad = runner;
    bad.width = std::numeric_limits<double>::quiet_NaN();
    assert(!eligible(bad,view,config,g));
    bad = runner;
    bad.feet.x = std::numeric_limits<double>::infinity();
    assert(!eligible(bad,view,config,g));
    auto center = sprintChip(runner, []{return 0.5f;});
    assert(center.position.x == runner.feet.x && center.position.y == runner.feet.y+0.1);
    assert(center.position.z == runner.feet.z && std::abs(center.scale - 0.14f) < 1e-6);
    assert(center.velocityPerSecond.y == 3.f && center.velocityPerSecond.x == 0. &&
           center.velocityPerSecond.z == 0.);
    debris::World world;
    world.config.enabled=true;
    world.config.maxObjects=1;
    debris::Random rng{123};
    assert(spawnSprintChip(world,rng,center,"minecraft:grass_block",7));
    assert(!spawnSprintChip(world,rng,center,"minecraft:dirt",0));
    auto const& body=world.bodies().front();
    assert(body.transientParticle && body.sprintParticle && body.name=="minecraft:grass_block" && body.data==7);
    assert(body.position.y==runner.feet.y+.1 && body.velocity.y==3. && body.velocity.x==0.);
    assert(body.uvSize==.25 && body.u>=0 && body.u<=.75 && body.v>=0 && body.v<=.75);
    for(int i=0;i<3;++i) assert(body.angular[i]>=0. && body.angular[i]<4.);
    std::minstd_rand engine(321);
    for (int i=0; i<10000; ++i) {
        auto chip = sprintChip(runner, [&]{return std::generate_canonical<float,24>(engine);});
        auto const& velocity = chip.velocityPerSecond;
        assert(chip.scale >= 0.11f && chip.scale <= 0.17f);
        assert(std::abs(chip.position.x-runner.feet.x) <= runner.width/2);
        assert(std::abs(chip.position.z-runner.feet.z) <= runner.width/2);
        assert(velocity.y > 0.);
        assert(std::abs(std::hypot(velocity.x,velocity.y,velocity.z)-3.) < 1e-6);
    }
    std::puts("Passed sprint eligibility, camera range, block position and 10000 randomized launch checks.");
}
