#include "BlockScanCache.h"
#include "DynamicBlocks.h"
#include <cassert>
#include <chrono>
#include <cstdio>

using namespace physics_pro::dynamic_blocks;
struct State {
    std::string_view id;
    int variant=-1;
};

int main() {
    Catalog rules;
    rules.apply(defaults());
    unsigned calls=0;
    auto match=[&](State const& state) {
        ++calls;
        return rules.findBedrock(state.id,state.variant);
    };
    State palette[]={{"minecraft:stone"},{"minecraft:kelp"},{"minecraft:gravel"},
        {"minecraft:seagrass",0},{"minecraft:seagrass",1},{"minecraft:wooden_door"},
        {"minecraft:trapdoor"},{"example:unregistered"}};
    using Cache=BlockScanCache<State,Rule>;
    Cache probe;
    assert(probe.find(palette[0],match)==nullptr);
    assert(probe.find(palette[0],match)==nullptr && calls==1);
    assert(probe.find(palette[1],match)!=nullptr);
    assert(probe.find(palette[1],match)!=nullptr && calls==2);
    std::array<State,512> overflow{};
    for(size_t i=0;i<overflow.size();++i) overflow[i]=palette[i%std::size(palette)];
    for(unsigned pass=0;pass<3;++pass)
        for(auto const& s:overflow) {
            auto* actual=probe.find(s,match);
            assert(actual==match(s));
        }
    auto run=[&](bool cached) {
        using Clock=std::chrono::steady_clock;
        calls=0;
        auto start=Clock::now();
        std::uint64_t digest=0;
        for(unsigned tick=0;tick<400;++tick) {
            Cache scan;
            for(unsigned i=0;i<1600;++i) {
                auto const& state=palette[((i/13)+tick)%std::size(palette)];
                auto* rule=cached?scan.find(state,match):match(state);
                digest=digest*31+(rule?unsigned(rule->type)+1:0);
            }
        }
        auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        std::printf("%s %u catalog calls in %.3f ms\n",cached?"cached":"direct",calls,ms);
        return digest;
    };
    auto direct=run(false);
    auto cached=run(true);
    assert(cached==direct && calls<640000);
    auto draft=defaults();
    draft.global.enabled=false;
    rules.apply(draft);
    Cache next;
    assert(!next.find(palette[1],match));
    std::puts("Repeated states, misses, collisions, variants and rule reload passed");
}
