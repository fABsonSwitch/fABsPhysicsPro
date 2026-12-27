#include "LiquidParameters.h"
#include "client/LiquidClient.h"
#include "BlockDebrisRules.h"
#if __has_include(<nlohmann/json.hpp>)
#include "BlockDebrisConfig.h"
#endif
#include <cassert>
#include <iostream>
#include <limits>

namespace liquid=physics_pro::liquid;
namespace debris=physics_pro::debris;
using liquid::V;
static auto air=[](liquid::BlockKey){return liquid::Voxel::Empty;};
static auto noSink=[](liquid::Contact,physics_pro::Vector){assert(false);};
static bool close(V a,V b){return (a-b).square()<1.e-9f;}

static void limits() {
    using namespace liquid;
    static_assert(javaParticleLimit(std::nullopt)==4194304);
    static_assert(javaParticleLimit(-1)==1 && javaParticleLimit(0)==1);
    static_assert(javaParticleLimit(5242880)==4194304);
    static_assert(effectiveParticleLimit(4096,262144)==4096);
    static_assert(effectiveParticleLimit(3072,1234)==1234);
    Settings settings;
    assert(settings.liquidComputeMaxParticles==5242880 && settings.valid());
    settings.liquidComputeMaxParticles.reset();
    assert(clientConfig(settings).capacity==3072 && settings.valid());
    settings.cpuParticleBudget=70;
    settings.liquidComputeMaxParticles=19;
    Solver simulation(clientConfig(settings));
    assert(simulation.settings().capacity==19);
    auto const initial=batch({},Outlet::Up,4,true).value();
    auto const steady=batch({},Outlet::Up,4,false).value();
    assert(simulation.enqueue(initial)==128 && simulation.data().size()==19);
    auto start=simulation.advance(air,noSink);
    assert(start.admitted==128 && start.retired==0 && simulation.data().size()==19);
    assert(simulation.enqueue(steady)==52);
    auto step=simulation.advance(air,noSink);
    assert(step.retired==19 && step.admitted==52 && simulation.data().size()==19);
    settings.liquidComputeMaxParticles=80;
    assert(clientConfig(settings).capacity==70);
    settings.liquidComputeMaxParticles=0;
    assert(clientConfig(settings).capacity==1);
}

static void gravity() {
    using namespace liquid;
    constexpr V defaultGravity{0,-9.81f,0};
    debris::RuleBook rules;
    assert(close(worldGravity(static_cast<debris::RuleBook const*>(nullptr),1),defaultGravity));
    assert(close(worldGravity(&rules,0),defaultGravity));
    rules.settings.dimension[0].gravity={1,2,3};
    rules.settings.dimension[1].gravity={0,0,0};
    rules.settings.dimension[2].gravity={-3,-8.25,4};
#if __has_include(<nlohmann/json.hpp>)
    auto data=debris::config::defaults();
    data["client"]["customizedGravities"]=debris::config::Json::array({
        "minecraft:the_end",-3,-8.25,4,
        "minecraft:the_nether",0,0,0,
        "minecraft:overworld",1,2,3});
    rules=debris::config::parse(data);
#endif
    assert(close(worldGravity(&rules,0),{1,2,3}) && close(worldGravity(&rules,1),{}));
    assert(close(worldGravity(&rules,2),{-3,-8.25,4}));
    assert(close(worldGravity(&rules,-1),defaultGravity) && close(worldGravity(&rules,3),defaultGravity));
    Solver stream;
    assert(stream.enqueue({{},Outlet::West,1})==1);
    auto const id=stream.data().front().identity;
    for(int dimension:{0,1,2,3,1}) {
        auto const g=worldGravity(&rules,dimension);
        auto const before=stream.data().front();
        assert(stream.setGravity(g));
        assert(!stream.setGravity({1,std::numeric_limits<float>::quiet_NaN(),3}));
        assert(close(stream.settings().gravity,g));
        auto const step=stream.advance(air,noSink);
        assert(!step.missing && !step.retired && stream.data().size()==1);
        auto const& current=stream.data().front();
        assert(id==current.identity && close(current.previous,before.position));
        auto const v=before.velocity+g*timeStep;
        assert(close(current.position,before.position+v*timeStep));
        assert(close(current.velocity,v*Response(stream.settings()).damping));
    }
    rules.settings.dimension[0].gravity.y=std::numeric_limits<double>::infinity();
    assert(close(worldGravity(&rules,0),defaultGravity));
    rules.settings.dimension[0].gravity={0,1.e12,0};
    assert(close(worldGravity(&rules,0),defaultGravity));
    stream.clear();
    assert(stream.data().empty() && close(stream.settings().gravity,{}));
}

int main(){
    limits();gravity();
    std::cout<<"Liquid limits, optional fallback, dimension mapping, stream continuity and invalid gravity passed\n";
}
